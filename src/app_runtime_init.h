#pragma once

struct AppRuntimeInitOptions;

void InitializeRuntimePathsAndOptions(AppRuntimeInitOptions const& options);
void InitializeRuntimeLoggingAndPerfTrace(AppRuntimeInitOptions const& options);
void CleanupRuntimeProcessState(AppRuntimeInitOptions const& options);
