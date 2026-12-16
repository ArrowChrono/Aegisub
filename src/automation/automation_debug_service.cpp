// Copyright (c) 2026
//
// Permission to use, copy, modify, and distribute this software for any
// purpose with or without fee is hereby granted, provided that the above
// copyright notice and this permission notice appear in all copies.
//
// THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
// WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
// MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
// ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
// WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS; WHETHER IN AN
// ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
// OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.

#include "automation_debug_service.h"

#include "../options.h"
#include "automation_debug_adapter.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <iomanip>
#include <memory>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>

namespace Automation4 {
namespace {
struct AutomationDebugListenerConfig {
	unsigned short port = 0;
	bool require_token = true;
	std::string token;
};

std::string Trim(std::string value)
{
	auto const not_space = [](unsigned char ch) { return !std::isspace(ch); };
	value.erase(value.begin(), std::find_if(value.begin(), value.end(), not_space));
	value.erase(std::find_if(value.rbegin(), value.rend(), not_space).base(), value.end());
	return value;
}

std::string GenerateToken()
{
	std::random_device rd;
	std::mt19937_64 rng(
		(static_cast<uint64_t>(rd()) << 32) ^
		static_cast<uint64_t>(rd()));
	std::uniform_int_distribution<uint64_t> dist;

	std::ostringstream out;
	out << std::hex << std::setfill('0')
		<< std::setw(16) << dist(rng)
		<< std::setw(16) << dist(rng);
	return out.str();
}

unsigned short NormalizeListenPort(int value)
{
	if (value <= 0 || value > 65535)
		return 0;
	return static_cast<unsigned short>(value);
}

AutomationDebugListenerConfig LoadListenerConfig()
{
	AutomationDebugListenerConfig config;
	config.port = NormalizeListenPort(config::GetIntOptionOrDefault("Automation/Debug/Listen Port", config.port));
	config.require_token = config::GetBoolOptionOrDefault("Automation/Debug/Require Token", config.require_token);
	config.token = Trim(config::GetStringOptionOrDefault("Automation/Debug/Token", config.token));
	return config;
}

std::string ResolveExpectedToken(AutomationDebugListenerConfig const& config)
{
	if (!config.require_token)
		return {};
	if (!config.token.empty())
		return config.token;
	return GenerateToken();
}

}

class AutomationDebugService::Impl final {
	AutomationDebugService& service;
	std::mutex mutex;
	std::unique_ptr<DebugListener> listener;
	std::shared_ptr<AutomationDebugAdapter> active_adapter;
	std::thread active_adapter_thread;
	std::thread listener_thread;
	bool stop_requested = false;
	std::string token;

	void StopAdapter(std::shared_ptr<AutomationDebugAdapter> const& adapter)
	{
		if (adapter)
			adapter->Stop();
	}

	void JoinAdapterThread(std::thread& thread)
	{
		if (thread.joinable())
			thread.join();
	}

	void ReplaceActiveAdapter(std::shared_ptr<AutomationDebugAdapter> adapter)
	{
		std::shared_ptr<AutomationDebugAdapter> previous_adapter;
		std::thread previous_thread;
		{
			std::lock_guard<std::mutex> lock(mutex);
			previous_adapter = std::move(active_adapter);
			previous_thread = std::move(active_adapter_thread);
		}

		StopAdapter(previous_adapter);
		JoinAdapterThread(previous_thread);

		auto adapter_thread = std::thread([adapter] {
			adapter->Run();
		});

		bool should_discard = false;
		{
			std::lock_guard<std::mutex> lock(mutex);
			if (stop_requested)
				should_discard = true;
			else {
				active_adapter = std::move(adapter);
				active_adapter_thread = std::move(adapter_thread);
			}
		}
		if (!should_discard)
			return;

		StopAdapter(adapter);
		JoinAdapterThread(adapter_thread);
	}

	void AcceptLoop()
	{
		for (;;) {
			auto connection = listener->Accept();
			{
				std::lock_guard<std::mutex> lock(mutex);
				if (stop_requested)
					return;
			}
			if (!connection) {
				// A failed accept can be transient. Keep the advertised listener alive.
				std::this_thread::sleep_for(std::chrono::milliseconds(50));
				continue;
			}
			auto adapter = std::make_shared<AutomationDebugAdapter>(service, token, std::move(connection));
			ReplaceActiveAdapter(std::move(adapter));

			{
				std::lock_guard<std::mutex> lock(mutex);
				if (stop_requested)
					return;
			}
		}
	}

public:
	explicit Impl(AutomationDebugService& service)
	: service(service)
	{
	}

	bool Start(AutomationDebugLiveEndpoint& endpoint, AutomationDebugListenerConfig const& listener_config)
	{
		auto port = listener_config.port;
		listener = service.listen(port);
		if (!listener)
			return false;

		token = ResolveExpectedToken(listener_config);
		endpoint.available = true;
		endpoint.host = "127.0.0.1";
		endpoint.port = port;
		endpoint.token = token;

		listener_thread = std::thread([this] { AcceptLoop(); });
		return true;
	}

	void Stop()
	{
		std::shared_ptr<AutomationDebugAdapter> adapter;
		std::thread adapter_thread;
		{
			std::lock_guard<std::mutex> lock(mutex);
			stop_requested = true;
			adapter = std::move(active_adapter);
			adapter_thread = std::move(active_adapter_thread);
		}

		listener->Cancel();
		StopAdapter(adapter);
		if (listener_thread.joinable())
			listener_thread.join();
		JoinAdapterThread(adapter_thread);
	}
};

AutomationDebugService::AutomationDebugService(Listen factory) : listen(factory) {}

AutomationDebugService::~AutomationDebugService()
{
	SetEnabled(false);
}

bool AutomationDebugService::IsEnabled() const
{
	std::lock_guard<std::mutex> lock(mutex);
	return enabled;
}

bool AutomationDebugService::SetEnabled(bool value)
{
	std::unique_ptr<Impl> old_impl;
	std::shared_ptr<AutomationDebugSession> detached_session;

	{
		std::lock_guard<std::mutex> lock(mutex);
		if (enabled == value)
			return enabled;

		if (!value) {
			enabled = false;
			client_connected = false;
			client_configured = false;
			launch_configuration = {};
			detached_session = current_session;
			current_session.reset();
			endpoint = {};
			old_impl = std::move(impl);
			++state_version;
			cv.notify_all();
		}
	}

	if (!value) {
		if (detached_session)
			detached_session->Detach();
		if (old_impl)
			old_impl->Stop();
		return false;
	}

	auto listener_config = LoadListenerConfig();
	AutomationDebugLiveEndpoint new_endpoint;
	auto new_impl = std::make_unique<Impl>(*this);
	if (!new_impl->Start(new_endpoint, listener_config))
		return false;

	{
		std::lock_guard<std::mutex> lock(mutex);
		enabled = true;
		client_connected = false;
		client_configured = false;
		launch_configuration = {};
		endpoint = std::move(new_endpoint);
		impl = std::move(new_impl);
		++state_version;
		cv.notify_all();
	}
	return true;
}

bool AutomationDebugService::Toggle()
{
	return SetEnabled(!IsEnabled());
}

AutomationDebugLiveEndpoint AutomationDebugService::GetEndpoint() const
{
	std::lock_guard<std::mutex> lock(mutex);
	return endpoint;
}

AutomationDebugServiceStateSnapshot AutomationDebugService::GetStateSnapshot() const
{
	std::lock_guard<std::mutex> lock(mutex);
	return {
		state_version,
		enabled,
		client_connected,
		client_configured,
		session_generation,
		endpoint
	};
}

AutomationDebugServiceStateSnapshot AutomationDebugService::WaitForStateChange(size_t after_version) const
{
	std::unique_lock<std::mutex> lock(mutex);
	cv.wait(lock, [&] {
		return state_version != after_version;
	});
	return {
		state_version,
		enabled,
		client_connected,
		client_configured,
		session_generation,
		endpoint
	};
}

AutomationDebugLaunchRequest AutomationDebugService::GetLaunchConfiguration() const
{
	std::lock_guard<std::mutex> lock(mutex);
	return launch_configuration;
}

void AutomationDebugService::SetLaunchConfiguration(AutomationDebugLaunchRequest request)
{
	std::lock_guard<std::mutex> lock(mutex);
	launch_configuration = std::move(request);
}

bool AutomationDebugService::ReportClientState(bool connected, bool configured)
{
	std::lock_guard<std::mutex> lock(mutex);
	if (connected && local_session)
		return false;
	if (client_connected == connected && client_configured == configured)
		return true;

	client_connected = connected;
	client_configured = configured;
	++state_version;
	cv.notify_all();
	return true;
}

void AutomationDebugService::NotifyStateChange()
{
	std::lock_guard<std::mutex> lock(mutex);
	++state_version;
	cv.notify_all();
}

std::shared_ptr<AutomationDebugSession> AutomationDebugService::GetCurrentSession() const
{
	std::lock_guard<std::mutex> lock(mutex);
	return current_session;
}

bool AutomationDebugService::HasLocalSession() const
{
	std::scoped_lock lock(mutex);
	return static_cast<bool>(local_session);
}

bool AutomationDebugService::OwnsLocalSession(std::shared_ptr<AutomationDebugSession> const& session) const
{
	std::scoped_lock lock(mutex);
	return session && local_session == session;
}

std::shared_ptr<AutomationDebugSession> AutomationDebugService::PrepareLocalSession(
	AutomationDebugTarget target,
	AutomationDebugLaunchRequest request)
{
	std::scoped_lock lock(mutex);
	if (local_session)
		throw std::runtime_error("a local automation debug session is already active");
	if (client_connected)
		throw std::runtime_error("a remote automation debug client is connected");
	if (current_session && current_session->GetStateSnapshot().invocation_active)
		throw std::runtime_error("a remote automation debug session is active");

	request.nonblocking = false;
	auto session = std::make_shared<AutomationDebugSession>(std::move(request));
	session->SetTarget(std::move(target));
	local_session = session;
	++session_generation;
	++state_version;
	cv.notify_all();
	return session;
}

std::shared_ptr<AutomationDebugSession> AutomationDebugService::PrepareSession(
	AutomationDebugTarget target,
	AutomationDebugLaunchRequest request)
{
	std::shared_ptr<AutomationDebugSession> detached_session;
	std::shared_ptr<AutomationDebugSession> session;

	{
		std::lock_guard<std::mutex> lock(mutex);
		if (local_session)
			throw std::runtime_error("a local automation debug session is active");
		if (current_session && current_session->GetStateSnapshot().invocation_active)
			throw std::runtime_error("a remote automation debug session is active");
		if (!enabled || !client_configured)
			return {};

		if (!request.enabled)
			request = launch_configuration;

		request.enabled = true;
		request.nonblocking = false;

		session = std::make_shared<AutomationDebugSession>(std::move(request));
		session->SetTarget(std::move(target));

		detached_session = current_session;
		current_session = session;
		++session_generation;
		++state_version;
		cv.notify_all();
	}

	if (detached_session && detached_session != session)
		detached_session->Detach();

	return session;
}

void AutomationDebugService::ClearSession(std::shared_ptr<AutomationDebugSession> const& session)
{
	std::shared_ptr<AutomationDebugSession> detached_session;

	{
		std::lock_guard<std::mutex> lock(mutex);
		if (session && local_session == session) {
			detached_session = local_session;
			local_session.reset();
			++session_generation;
			++state_version;
			cv.notify_all();
		}
		else if (session && current_session == session) {
			detached_session = current_session;
			current_session.reset();
			++session_generation;
			++state_version;
			cv.notify_all();
		}
	}

	if (detached_session)
		detached_session->Detach();
}

}
