include_guard(GLOBAL)
include("${CMAKE_CURRENT_LIST_DIR}/GacuiAsyncDelay.cmake")

# RPC validation does not consume source positions. Building the sorted map for
# every node of a large generated AST is quadratic and can exhaust the codegen
# deadline even for valid resources. Match Workflow_GenerateAssembly: prepare
# the map only when Workflow_TranslateErrors needs it, without skipping validation.
function(aegisub_prepare_gacui_compiler source output)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source}")
    file(READ "${source}" compiler)
    string(REPLACE "\r\n" "\n" compiler "${compiler}")
    string(SHA256 source_sha256 "${compiler}")
    if(NOT source_sha256 STREQUAL "73640378ba563af6acac57878caf8c4d8f3a133c75dca0798251b2248f33f110")
        message(FATAL_ERROR
            "The pinned GacUI compiler fingerprint changed; review the diagnostic mapping adaptation")
    endif()

    set(before [=[
			auto manager = compiled->metadata;
			manager->rpcMetadata = nullptr;
			Workflow_RecordModuleScriptPositions(context, compiled);
]=])
    set(after [=[
			auto manager = compiled->metadata;
			manager->rpcMetadata = nullptr;
]=])
    _aegisub_gacui_replace_once(compiler "${before}" "${after}")

    set(before [=[
				ValidateModuleRPC(manager.Obj(), aggregate);
				if (manager->errors.Count() > 0)
				{
					Workflow_TranslateErrors(context, manager.Obj(), errors);
]=])
    set(after [=[
				ValidateModuleRPC(manager.Obj(), aggregate);
				if (manager->errors.Count() > 0)
				{
					Workflow_RecordModuleScriptPositions(context, compiled);
					Workflow_TranslateErrors(context, manager.Obj(), errors);
]=])
    _aegisub_gacui_replace_once(compiler "${before}" "${after}")

    get_filename_component(output_directory "${output}" DIRECTORY)
    file(MAKE_DIRECTORY "${output_directory}")
    set(template "${output}.in")
    file(WRITE "${template}" "${compiler}")
    configure_file("${template}" "${output}" COPYONLY)
endfunction()
