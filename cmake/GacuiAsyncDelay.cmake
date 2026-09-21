include_guard(GLOBAL)

# Release 1.4.1.2 snapshots and removes due delays before invoking ordinary
# callbacks. A callback entering the framework's own ShowModal/RunOneCycle loop
# then strands those delays on its outer stack. Claim each delay immediately
# before dispatch instead, just as the pinned runtime already does for tasks.
# Reference: Import/GacUI.cpp, SharedAsyncService::ExecuteAsyncTasks and
# FakeDialogServiceBase::ShowModalDialogAndDelete. Keep the submodule untouched.

function(_aegisub_gacui_replace_once variable before after)
    string(LENGTH "${${variable}}" original_length)
    string(LENGTH "${before}" snippet_length)
    string(REPLACE "${before}" "" without_snippet "${${variable}}")
    string(LENGTH "${without_snippet}" remaining_length)
    math(EXPR removed_length "${original_length} - ${remaining_length}")
    if(NOT removed_length EQUAL snippet_length)
        message(FATAL_ERROR
            "The pinned GacUI async-delay snippet did not match exactly once; review the adaptation")
    endif()
    string(REPLACE "${before}" "${after}" patched "${${variable}}")
    set("${variable}" "${patched}" PARENT_SCOPE)
endfunction()

function(aegisub_prepare_gacui_async_delay source output)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source}")
    file(READ "${source}" _gacui_patched)
    # Git checkout line-ending policy must not change the pinned fingerprint.
    string(REPLACE "\r\n" "\n" _gacui_patched "${_gacui_patched}")
    string(SHA256 source_sha256 "${_gacui_patched}")
    if(NOT source_sha256 STREQUAL "24e30c5e36aa3292288398cbf20bdac83b8cccb8c7eb591f6d02008bc8e72726")
        message(FATAL_ERROR
            "The pinned GacUI source fingerprint changed; review GacuiAsyncDelay.cmake before updating the runtime")
    endif()

    set(before [=[
						item->status=INativeDelay::Executing;
						executableDelayItems.Add(item);
						delayItems.RemoveAt(i);
]=])
    set(after [=[
						// Leave unstarted delays pending for nested modal loops.
						executableDelayItems.Add(item);
]=])
    _aegisub_gacui_replace_once(_gacui_patched "${before}" "${after}")

    set(before [=[
			for (auto item : executableDelayItems)
			{
				if(item->executeInMainThread)
]=])
    set(after [=[
			for (auto item : executableDelayItems)
			{
				bool execute = false;
				SPIN_LOCK(taskListLock)
				{
					// Another callback may already have executed, cancelled or
					// delayed this snapshot entry while running a nested loop.
					if (item->status == INativeDelay::Pending &&
						DateTime::UtcTime() >= item->executeUtcTime &&
						delayItems.Remove(item.Obj()))
					{
						item->status = INativeDelay::Executing;
						execute = true;
					}
				}
				if (!execute) continue;
				if(item->executeInMainThread)
]=])
    _aegisub_gacui_replace_once(_gacui_patched "${before}" "${after}")

    get_filename_component(output_directory "${output}" DIRECTORY)
    file(MAKE_DIRECTORY "${output_directory}")
    # configure_file preserves the C++ output timestamp when content is equal.
    # A build-local copy also supports the project's CMake 3.16 floor without
    # interpreting source contents or adding a newline to the generated file.
    set(template "${output}.in")
    file(WRITE "${template}" "${_gacui_patched}")
    configure_file("${template}" "${output}" COPYONLY)
endfunction()
