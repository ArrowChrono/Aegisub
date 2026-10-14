#include <windows.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <regex>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
constexpr uint32_t maximum_payload = 65536;
long long Timestamp() {
	return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}
std::string JsonString(std::string const& value) {
	std::string result = "\"";
	constexpr char hex[] = "0123456789abcdef";
	for (unsigned char byte : value) {
		if (byte == '"' || byte == '\\') {
			result += '\\';
			result += static_cast<char>(byte);
		}
		else if (byte < 32) {
			result += R"(\u00)";
			result += hex[byte >> 4];
			result += hex[byte & 15];
		}
		else
			result += static_cast<char>(byte);
	}
	result += '"';
	return result;
}
std::string CompactJson(std::string const& value) {
	std::string result;
	bool quoted = false, escaped = false;
	for (char byte : value) {
		if (quoted) {
			result += byte;
			if (escaped)
				escaped = false;
			else if (byte == '\\')
				escaped = true;
			else if (byte == '"')
				quoted = false;
		}
		else if (byte == '"') {
			quoted = true;
			result += byte;
		}
		else if (byte != ' ' && byte != '\t' && byte != '\r' && byte != '\n')
			result += byte;
	}
	if (quoted || escaped)
		throw std::runtime_error("Unterminated protocol JSON string");
	return result.empty() ? "null" : result;
}
struct Peer {
	HANDLE pipe = INVALID_HANDLE_VALUE;
	HANDLE event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	OVERLAPPED connection{};
	bool connected = false, accepting = false;
	unsigned handshakes = 0, activities = 0, clears = 0, pongs = 0, connections = 0, command_id = 0, last_connection = 0;
	std::string endpoint, commands, trace, snapshot, last = "null";
	std::vector<char> bytes;
	std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + std::chrono::seconds(180);
	~Peer() {
		Close();
		if (event)
			CloseHandle(event);
	}
	void Close() {
		if (pipe != INVALID_HANDLE_VALUE) {
			CancelIoEx(pipe, nullptr);
			CloseHandle(pipe);
		}
		pipe = INVALID_HANDLE_VALUE;
		connected = false;
		accepting = false;
		bytes.clear();
	}
	void Save() {
		std::ofstream out(snapshot + ".tmp", std::ios::trunc);
		out << "{\"connected\":" << (connected ? "true" : "false") << ",\"connections\":" << connections << ",\"handshakes\":" << handshakes << ",\"activities\":" << activities << ",\"clears\":" << clears << ",\"pongs\":" << pongs << ",\"command_id\":" << command_id << ",\"last_connection\":" << last_connection << ",\"last\":" << last << "}";
		out.close();
		if (!out)
			throw std::runtime_error("Snapshot temporary write failed");
		auto const publication_deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(150);
		unsigned retries = 0;
		DWORD last_error = ERROR_SUCCESS;
		while (!MoveFileExA((snapshot + ".tmp").c_str(), snapshot.c_str(), MOVEFILE_REPLACE_EXISTING)) {
			auto const error = GetLastError();
			last_error = error;
			if ((error != ERROR_SHARING_VIOLATION && error != ERROR_LOCK_VIOLATION && error != ERROR_ACCESS_DENIED) || std::chrono::steady_clock::now() >= publication_deadline)
				throw std::runtime_error("Snapshot publication failed; Windows error=" + std::to_string(error) + "; retries=" + std::to_string(retries));
			++retries;
			Sleep(5);
		}
		if (retries)
			std::cerr << R"({"event":"snapshot-publication-retry","retry_count":)" << retries << R"(,"last_windows_error":)" << last_error << R"(,"timestamp_ms":)" << Timestamp() << "}\n";
	}
	void Record(char const *direction, uint32_t opcode, std::string const& body) {
		std::ofstream out(trace, std::ios::app);
		out << R"({"timestamp_ms":)" << Timestamp() << R"(,"connection":)" << connections << R"(,"direction":")" << direction << R"(","opcode":)" << opcode << R"(,"length":)" << body.size() << R"(,"header":[)";
		std::array<uint32_t, 2> header{opcode, static_cast<uint32_t>(body.size())};
		auto raw = reinterpret_cast<unsigned char const *>(header.data());
		for (unsigned i = 0; i < 8; ++i)
			out << (i ? "," : "") << static_cast<unsigned>(raw[i]);
		out << R"(],"raw_payload":)" << JsonString(body) << R"(,"payload":)" << CompactJson(body) << "}\n";
	}
	void Write(uint32_t opcode, std::string const& body, bool terminal_clear = false, std::string const& nonce = {}) {
		if (body.size() > maximum_payload)
			throw std::runtime_error("Oversized peer reply");
		std::array<uint32_t, 2> header{opcode, static_cast<uint32_t>(body.size())};
		std::vector<char> packet(8 + body.size());
		std::memcpy(packet.data(), header.data(), 8);
		std::memcpy(packet.data() + 8, body.data(), body.size());
		HANDLE done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
		if (!done)
			throw std::runtime_error("Write event unavailable; Windows error=" + std::to_string(GetLastError()));
		OVERLAPPED operation{};
		operation.hEvent = done;
		DWORD count = 0;
		bool ok = WriteFile(pipe, packet.data(), static_cast<DWORD>(packet.size()), &count, &operation) != FALSE;
		DWORD error = ok ? ERROR_SUCCESS : GetLastError();
		if (!ok && error == ERROR_IO_PENDING) {
			if (WaitForSingleObject(done, 500) == WAIT_OBJECT_0) {
				ok = GetOverlappedResult(pipe, &operation, &count, FALSE) != FALSE;
				error = ok ? ERROR_SUCCESS : GetLastError();
			}
			else {
				error = ERROR_TIMEOUT;
				CancelIoEx(pipe, &operation);
				if (WaitForSingleObject(done, 500) != WAIT_OBJECT_0)
					TerminateProcess(GetCurrentProcess(), 2);
			}
		}
		CloseHandle(done);
		if (!ok || count != packet.size()) {
			if (terminal_clear && !ok && (error == ERROR_BROKEN_PIPE || error == ERROR_NO_DATA || error == ERROR_PIPE_NOT_CONNECTED)) {
				std::string const event = R"({"event":"terminal-clear-ack-unreachable","connection":)" + std::to_string(connections) + R"(,"nonce":)" + nonce + R"(,"activity":null,"windows_error":)" + std::to_string(error) + R"(,"timestamp_ms":)" + std::to_string(Timestamp()) + "}";
				std::ofstream(trace, std::ios::app) << event << '\n';
				std::cerr << event << '\n';
				Close();
				return;
			}
			if (ok)
				error = ERROR_WRITE_FAULT;
			throw std::runtime_error("Bounded peer write failed; Windows error=" + std::to_string(error) + "; opcode=" + std::to_string(opcode) + "; terminal_clear=" + std::to_string(terminal_clear));
		}
		Record("send", opcode, body);
	}
	void Listen() {
		pipe = CreateNamedPipeA(endpoint.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE, PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, maximum_payload, maximum_payload, 0, nullptr);
		if (pipe == INVALID_HANDLE_VALUE)
			throw std::runtime_error("Private named pipe creation failed");
		ResetEvent(event);
		connection = {};
		connection.hEvent = event;
		if (ConnectNamedPipe(pipe, &connection))
			connected = true;
		else if (GetLastError() == ERROR_PIPE_CONNECTED)
			connected = true;
		else if (GetLastError() == ERROR_IO_PENDING)
			accepting = true;
		else
			throw std::runtime_error("Named pipe accept failed");
		if (connected)
			++connections;
	}
	void Tick() {
		if (pipe == INVALID_HANDLE_VALUE)
			Listen();
		if (accepting && WaitForSingleObject(event, 0) == WAIT_OBJECT_0) {
			DWORD count = 0;
			if (!GetOverlappedResult(pipe, &connection, &count, FALSE)) {
				Close();
				return;
			}
			accepting = false;
			connected = true;
			++connections;
		}
		if (!connected)
			return;
		DWORD available = 0;
		if (!PeekNamedPipe(pipe, nullptr, 0, nullptr, &available, nullptr)) {
			Close();
			return;
		}
		if (available) {
			std::array<char, 4096> chunk{};
			DWORD count = 0;
			OVERLAPPED read{};
			HANDLE done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
			read.hEvent = done;
			bool ok = ReadFile(pipe, chunk.data(), std::min<DWORD>(available, static_cast<DWORD>(chunk.size())), &count, &read) != FALSE;
			if (!ok && GetLastError() == ERROR_IO_PENDING) {
				if (WaitForSingleObject(done, 500) == WAIT_OBJECT_0)
					ok = GetOverlappedResult(pipe, &read, &count, FALSE) != FALSE;
				else {
					CancelIoEx(pipe, &read);
					if (WaitForSingleObject(done, 500) != WAIT_OBJECT_0)
						TerminateProcess(GetCurrentProcess(), 2);
				}
			}
			CloseHandle(done);
			if (!ok) {
				Close();
				return;
			}
			bytes.insert(bytes.end(), chunk.begin(), chunk.begin() + count);
			if (bytes.size() > maximum_payload + 8)
				throw std::runtime_error("Bounded packet buffer exceeded");
		}
		while (bytes.size() >= 8) {
			std::array<uint32_t, 2> header{};
			std::memcpy(header.data(), bytes.data(), 8);
			if (header[1] > maximum_payload)
				throw std::runtime_error("Oversized client packet");
			if (bytes.size() < 8 + header[1])
				break;
			std::string body(bytes.data() + 8, header[1]);
			bytes.erase(bytes.begin(), bytes.begin() + 8 + header[1]);
			Record("receive", header[0], body);
			if (header[0] == 0) {
				++handshakes;
				Write(1, R"({"cmd":"DISPATCH","evt":"READY","data":{}})");
			}
			else if (header[0] == 1) {
				std::smatch nonce;
				if (!std::regex_search(body, nonce, std::regex(R"re("nonce"\s*:\s*("(?:[^"\\]|\\.)*"))re")))
					throw std::runtime_error("Activity nonce missing");
				last = body;
				last_connection = connections;
				bool const terminal_clear = std::regex_search(body, std::regex(R"re("activity"\s*:\s*null)re"));
				if (terminal_clear)
					++clears;
				else
					++activities;
				Write(1, R"({"cmd":"SET_ACTIVITY","evt":null,"nonce":)" + nonce[1].str() + R"(,"data":{}})", terminal_clear, nonce[1].str());
			}
			else if (header[0] == 3)
				Write(4, body);
			else if (header[0] == 4)
				++pongs;
			else
				throw std::runtime_error("Unexpected client opcode");
		}
	}
	bool Commands() {
		std::ifstream input(commands);
		std::string line;
		while (std::getline(input, line)) {
			if (input.eof())
				break;
			if (line.size() > 1024)
				throw std::runtime_error("Oversized control command");
			std::smatch id, op;
			if (!std::regex_search(line, id, std::regex(R"re("id"\s*:\s*(\d+))re")) || !std::regex_search(line, op, std::regex(R"re("op"\s*:\s*"([a-z]+)")re")))
				throw std::runtime_error("Invalid control command");
			unsigned next = static_cast<unsigned>(std::stoul(id[1].str()));
			if (next <= command_id)
				continue;
			if (next != command_id + 1)
				throw std::runtime_error("Nonsequential command id");
			if (op[1] == "shutdown") {
				command_id = next;
				Save();
				return false;
			}
			if (op[1] == "disconnect")
				Close();
			else if (op[1] == "ping") {
				if (!connected)
					throw std::runtime_error("PING without connection");
				Write(3, R"({"probe":"private-ping"})");
			}
			else
				throw std::runtime_error("Unknown control operation");
			command_id = next;
		}
		return true;
	}
};
}
int main(int argc, char **argv) {
	try {
		if (argc != 5 || !std::regex_match(argv[1], std::regex(R"re(\\\\\.\\pipe\\aegisub-discord-e2e-[0-9a-f]{32})re")))
			throw std::runtime_error("Expected private GUID pipe and three relative artifact paths");
		Peer peer;
		peer.endpoint = argv[1];
		peer.commands = argv[2];
		peer.trace = argv[3];
		peer.snapshot = argv[4];
		while (peer.Commands()) {
			if (std::chrono::steady_clock::now() >= peer.deadline)
				throw std::runtime_error("Peer total deadline exceeded");
			peer.Tick();
			peer.Save();
			Sleep(20);
		}
		return 0;
	}
	catch (std::exception const& error) {
		std::cerr << error.what() << '\n';
		return 1;
	}
}
