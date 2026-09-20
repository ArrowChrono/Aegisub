#pragma once

#include <functional>

struct AppRuntimeInitOptions;

void InitializeRuntimeOptionalFacilities(AppRuntimeInitOptions const& options);
void ShutdownRuntimeApplicationServices(AppRuntimeInitOptions const& options);
void CleanupRuntimeOptionalFacilities(AppRuntimeInitOptions const& options);
void RunRuntimeHostCleanup(std::function<void()> const& cleanup, char const *facility) noexcept;
