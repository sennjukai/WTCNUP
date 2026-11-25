cmake_minimum_required(VERSION 3.25)

project(WTCNUP VERSION 1.2.0 LANGUAGES CXX RC)

# 单配置/多配置生成器都把 EXE 放在 build\ 根下，保持文档中的产物路径不变
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_BINARY_DIR}")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# 静态 CRT：产物只依赖 Windows 自带 DLL，不需要 VC++ 运行库
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_compile_options(
    /utf-8
    /W4
    /EHsc
    /permissive-
    /Zc:__cplusplus
)

add_executable(WTCNUP WIN32
    src/main.cpp
    src/common.cpp
    src/net.cpp
    src/zip.cpp
    src/system.cpp
    src/update.cpp
    src/app.cpp
    src/ui.cpp
    src/ui_typography.h
    src/community.cpp
    src/community_submission_v2.cpp
    src/community_ed25519.cpp
    src/community_index.cpp
    src/community_index_document.cpp
    src/community_index_signer.cpp
    src/community_index_signed.cpp
    src/community_index_service.cpp
    src/community_current_state.cpp
    src/community_index_adapter.cpp
    src/community_release_resolver.cpp
    src/community_release_install.cpp
    src/community_install_rollback.cpp
    src/community_ui.cpp
    src/community_page.cpp
    src/resources.rc
)

target_include_directories(WTCNUP PRIVATE src)





# 清单文件由 resources.rc 以资源形式嵌入；关闭链接器自动生成的清单，避免资源重复
target_link_options(WTCNUP PRIVATE "/MANIFEST:NO")

target_compile_definitions(WTCNUP PRIVATE
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _WIN32_WINNT=0x0A00
    WINVER=0x0A00
)

target_link_libraries(WTCNUP PRIVATE
    user32
    gdi32
    shell32
    ole32
    oleaut32
    shlwapi
    winhttp
    bcrypt
    normaliz
    dwmapi
    comctl32
    advapi32
    d2d1
    dwrite
    uuid
    windowscodecs
)

# Phase 4 v2 GitHub submission loopback test (no real GitHub/credentials).
add_executable(WTCNUP-CommunityMockV2Test EXCLUDE_FROM_ALL
    src/common.cpp src/net.cpp src/community.cpp
    src/community_submission_v2.cpp src/community_v2_mock_test.cpp)
target_include_directories(WTCNUP-CommunityMockV2Test PRIVATE src)
target_compile_definitions(WTCNUP-CommunityMockV2Test PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 WINVER=0x0A00)
target_link_libraries(WTCNUP-CommunityMockV2Test PRIVATE
    shell32 ole32 winhttp bcrypt normaliz advapi32 user32 uuid)

# Phase 0：独立的社区投稿测试工具（不包含更新器 UI/更新链路）
add_executable(WTCNUP-CommunityTest
    src/common.cpp
    src/net.cpp
    src/community.cpp
    src/community_submission_v2.cpp
    src/community_cli.cpp
)
target_include_directories(WTCNUP-CommunityTest PRIVATE src)
target_compile_definitions(WTCNUP-CommunityTest PRIVATE
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _WIN32_WINNT=0x0A00
    WINVER=0x0A00
)
target_link_libraries(WTCNUP-CommunityTest PRIVATE
    shell32
    ole32
    winhttp
    bcrypt
    normaliz
    advapi32
    user32
    uuid
)

# P2.10 Community index read-side test; does not alter the updater/UI.
add_executable(WTCNUP-CommunityIndexTest EXCLUDE_FROM_ALL
    src/common.cpp src/community_index.cpp src/community_index_test.cpp)
target_include_directories(WTCNUP-CommunityIndexTest PRIVATE src)
target_compile_definitions(WTCNUP-CommunityIndexTest PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 WINVER=0x0A00)
target_link_libraries(WTCNUP-CommunityIndexTest PRIVATE
    shell32 ole32 winhttp bcrypt advapi32 user32 uuid)

# Phase 3.3.1 online Community index service; HTTPS + cache + parser tests.
add_executable(WTCNUP-CommunityIndexServiceTest EXCLUDE_FROM_ALL
    src/common.cpp src/net.cpp src/community_index.cpp
    src/community_index_service.cpp src/community_ed25519.cpp
    src/community_index_document.cpp src/community_index_signer.cpp
    src/community_index_signed.cpp src/community_index_service_test.cpp)
target_include_directories(WTCNUP-CommunityIndexServiceTest PRIVATE src)
target_compile_definitions(WTCNUP-CommunityIndexServiceTest PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 WINVER=0x0A00)
target_link_libraries(WTCNUP-CommunityIndexServiceTest PRIVATE
    shell32 ole32 winhttp bcrypt normaliz advapi32 user32 uuid)

# Phase 3.3.2-B C++ Schema v2 core; independent of the legacy v1/UI modules.
add_executable(WTCNUP-CommunitySubmissionV2Test EXCLUDE_FROM_ALL
    src/community_submission_v2.cpp src/community_submission_v2_test.cpp)
target_include_directories(WTCNUP-CommunitySubmissionV2Test PRIVATE src)
target_compile_definitions(WTCNUP-CommunitySubmissionV2Test PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 WINVER=0x0A00)
if(WIN32)
    target_link_libraries(WTCNUP-CommunitySubmissionV2Test PRIVATE bcrypt normaliz)
endif()

# Phase 3.3.2-F C++ v2 CLI (package/Git/pipeline; no network).
add_executable(WTCNUP-CommunityV2Cli EXCLUDE_FROM_ALL
    src/common.cpp src/zip.cpp src/community_submission_v2.cpp
    src/community_package_v2.cpp src/community_git_v2.cpp
    src/community_pipeline_v2.cpp src/community_v2_cli.cpp)
target_include_directories(WTCNUP-CommunityV2Cli PRIVATE src)
target_compile_definitions(WTCNUP-CommunityV2Cli PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 WINVER=0x0A00)
if(WIN32)
    target_link_libraries(WTCNUP-CommunityV2Cli PRIVATE
        shell32 ole32 bcrypt normaliz advapi32 user32 uuid)
endif()

# TP-D: GitHub Release exact-asset adapter (loopback test only).
add_executable(WTCNUP-CommunityReleaseGitHubTest EXCLUDE_FROM_ALL
    src/common.cpp src/net.cpp src/community_release_github.cpp
    src/community_release_branch.cpp src/community_release_github_test.cpp)
target_include_directories(WTCNUP-CommunityReleaseGitHubTest PRIVATE src)
target_compile_definitions(WTCNUP-CommunityReleaseGitHubTest PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 WINVER=0x0A00)
if(WIN32)
    target_link_libraries(WTCNUP-CommunityReleaseGitHubTest PRIVATE
        shell32 ole32 winhttp bcrypt advapi32 user32 uuid)
endif()

# TP-G: approved-packages fast-forward-only update (loopback test).
add_executable(WTCNUP-CommunityReleaseBranchTest EXCLUDE_FROM_ALL
    src/common.cpp src/net.cpp src/community_release_branch.cpp
    src/community_release_branch_test.cpp)
target_include_directories(WTCNUP-CommunityReleaseBranchTest PRIVATE src)
target_compile_definitions(WTCNUP-CommunityReleaseBranchTest PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 WINVER=0x0A00)
if(WIN32)
    target_link_libraries(WTCNUP-CommunityReleaseBranchTest PRIVATE
        shell32 ole32 winhttp bcrypt advapi32 user32 uuid)
endif()

# Phase 3.3.6: signed-index -> CommunityProject conversion (real index fixture).
add_executable(WTCNUP-CommunityPagePublishedTest EXCLUDE_FROM_ALL
    src/common.cpp src/community_page.cpp src/community_index.cpp
    src/community_ed25519.cpp src/community_index_document.cpp
    src/community_index_signer.cpp src/community_index_signed.cpp
    src/community_page_published_test.cpp)
target_include_directories(WTCNUP-CommunityPagePublishedTest PRIVATE src)
target_compile_definitions(WTCNUP-CommunityPagePublishedTest PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 WINVER=0x0A00)
if(WIN32)
    target_link_libraries(WTCNUP-CommunityPagePublishedTest PRIVATE bcrypt normaliz advapi32)
endif()

# Phase 3.3.6: exact GitHub Release-by-tag/Asset resolver.
add_executable(WTCNUP-CommunityReleaseResolverTest EXCLUDE_FROM_ALL
    src/common.cpp src/net.cpp src/community_release_resolver.cpp
    src/community_release_resolver_test.cpp)
target_include_directories(WTCNUP-CommunityReleaseResolverTest PRIVATE src)
target_compile_definitions(WTCNUP-CommunityReleaseResolverTest PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 WINVER=0x0A00)
if(WIN32)
    target_link_libraries(WTCNUP-CommunityReleaseResolverTest PRIVATE
        shell32 ole32 winhttp bcrypt advapi32 user32 uuid)
endif()

# Phase 3.3.6 real-GitHub smoke downloader (index/tag -> exact asset -> verify -> extract).
add_executable(WTCNUP-CommunityReleaseDownloaderTest EXCLUDE_FROM_ALL
    src/common.cpp src/net.cpp src/zip.cpp src/system.cpp src/update.cpp
    src/community_index.cpp src/community_ed25519.cpp src/community_index_document.cpp
    src/community_index_signer.cpp src/community_index_signed.cpp
    src/community_index_adapter.cpp src/community_release_resolver.cpp
    src/community_release_install.cpp src/community_install_rollback.cpp
    src/community_release_cli.cpp)
target_include_directories(WTCNUP-CommunityReleaseDownloaderTest PRIVATE src)
target_compile_definitions(WTCNUP-CommunityReleaseDownloaderTest PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 WINVER=0x0A00)
if(WIN32)
    target_link_libraries(WTCNUP-CommunityReleaseDownloaderTest PRIVATE
        shell32 ole32 shlwapi winhttp bcrypt normaliz advapi32 user32 uuid ws2_32)
endif()

# Client signed index service (HTTPS fetch + Ed25519 before parse).
add_executable(WTCNUP-CommunityIndexSignedServiceTest EXCLUDE_FROM_ALL
    src/common.cpp src/net.cpp src/community_index.cpp
    src/community_index_service.cpp src/community_ed25519.cpp
    src/community_index_document.cpp src/community_index_signer.cpp
    src/community_index_signed.cpp src/community_index_signed_service_test.cpp)
target_include_directories(WTCNUP-CommunityIndexSignedServiceTest PRIVATE src)
target_compile_definitions(WTCNUP-CommunityIndexSignedServiceTest PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 WINVER=0x0A00)
if(WIN32)
    target_link_libraries(WTCNUP-CommunityIndexSignedServiceTest PRIVATE
        shell32 ole32 winhttp bcrypt normaliz advapi32 user32 uuid)
endif()

# Client signed single-file CommunityIndex verification.
add_executable(WTCNUP-CommunityIndexSignedTest EXCLUDE_FROM_ALL
    src/common.cpp src/community_ed25519.cpp src/community_index.cpp
    src/community_index_document.cpp src/community_index_signer.cpp
    src/community_index_signed.cpp src/community_index_signed_test.cpp)
target_include_directories(WTCNUP-CommunityIndexSignedTest PRIVATE src)
target_compile_definitions(WTCNUP-CommunityIndexSignedTest PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 WINVER=0x0A00)
if(WIN32)
    target_link_libraries(WTCNUP-CommunityIndexSignedTest PRIVATE bcrypt normaliz advapi32)
endif()

# Review Artifact Binding (RA-1/RA-2 local model).
add_executable(WTCNUP-CommunityReviewArtifactTest EXCLUDE_FROM_ALL
    src/common.cpp src/community_review_artifact.cpp
    src/community_review_artifact_test.cpp)
target_include_directories(WTCNUP-CommunityReviewArtifactTest PRIVATE src)
target_compile_definitions(WTCNUP-CommunityReviewArtifactTest PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 WINVER=0x0A00)
if(WIN32)
    target_link_libraries(WTCNUP-CommunityReviewArtifactTest PRIVATE bcrypt)
endif()

# TP-E: canonical single-file CommunityIndex merge.
add_executable(WTCNUP-CommunityIndexDocumentTest EXCLUDE_FROM_ALL
    src/common.cpp src/community_index_document.cpp
    src/community_index_document_test.cpp)
target_include_directories(WTCNUP-CommunityIndexDocumentTest PRIVATE src)
target_compile_definitions(WTCNUP-CommunityIndexDocumentTest PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 WINVER=0x0A00
    _CRT_SECURE_NO_WARNINGS)
if(WIN32)
    target_link_libraries(WTCNUP-CommunityIndexDocumentTest PRIVATE bcrypt normaliz advapi32)
endif()

# TP-F: CommunityIndex Ed25519 signature record.
add_executable(WTCNUP-CommunityIndexSignerTest EXCLUDE_FROM_ALL
    src/common.cpp src/community_ed25519.cpp src/community_index_signer.cpp
    src/community_index_signer_test.cpp)
target_include_directories(WTCNUP-CommunityIndexSignerTest PRIVATE src)
target_compile_definitions(WTCNUP-CommunityIndexSignerTest PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 WINVER=0x0A00)
if(WIN32)
    target_link_libraries(WTCNUP-CommunityIndexSignerTest PRIVATE bcrypt)
endif()

# TP-F: portable Ed25519 sign/verify (TweetNaCl reference subset).
add_executable(WTCNUP-CommunityEd25519Test EXCLUDE_FROM_ALL
    src/community_ed25519.cpp src/community_ed25519_test.cpp)
target_include_directories(WTCNUP-CommunityEd25519Test PRIVATE src)
target_compile_definitions(WTCNUP-CommunityEd25519Test PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 WINVER=0x0A00)
if(WIN32)
    target_link_libraries(WTCNUP-CommunityEd25519Test PRIVATE bcrypt)
endif()

# TP-A/TP-B: Trusted Publisher local CLI (no Release/index writes).
add_executable(WTCNUP-CommunityPublisher EXCLUDE_FROM_ALL
    src/common.cpp src/zip.cpp src/community_submission_v2.cpp
    src/community_package_v2.cpp src/community_git_v2.cpp
    src/community_pipeline_v2.cpp src/community_ed25519.cpp
    src/community_index_signer.cpp
    src/community_publisher.cpp src/community_publisher_cli.cpp)
target_include_directories(WTCNUP-CommunityPublisher PRIVATE src)
target_compile_definitions(WTCNUP-CommunityPublisher PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 WINVER=0x0A00)
if(WIN32)
    target_link_libraries(WTCNUP-CommunityPublisher PRIVATE
        shell32 ole32 bcrypt normaliz advapi32 user32 uuid)
endif()

# TP-A/TP-B: Trusted Publisher local interfaces and merged-submission revalidation.
add_executable(WTCNUP-CommunityPublisherTest EXCLUDE_FROM_ALL
    src/common.cpp src/zip.cpp src/community_submission_v2.cpp
    src/community_package_v2.cpp src/community_git_v2.cpp
    src/community_pipeline_v2.cpp
    src/community_publisher.cpp src/community_publisher_test.cpp)
target_include_directories(WTCNUP-CommunityPublisherTest PRIVATE src)
target_compile_definitions(WTCNUP-CommunityPublisherTest PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 WINVER=0x0A00)
if(WIN32)
    target_link_libraries(WTCNUP-CommunityPublisherTest PRIVATE
        shell32 ole32 bcrypt normaliz advapi32 user32 uuid)
endif()

# Phase 3.3.4 C++ Trusted Pipeline (Git objects -> C++ package -> verify).
add_executable(WTCNUP-CommunityPipelineV2Test EXCLUDE_FROM_ALL
    src/common.cpp src/zip.cpp src/community_submission_v2.cpp
    src/community_package_v2.cpp src/community_git_v2.cpp
    src/community_pipeline_v2.cpp src/community_pipeline_v2_test.cpp)
target_include_directories(WTCNUP-CommunityPipelineV2Test PRIVATE src)
target_compile_definitions(WTCNUP-CommunityPipelineV2Test PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 WINVER=0x0A00)
if(WIN32)
    target_link_libraries(WTCNUP-CommunityPipelineV2Test PRIVATE
        shell32 ole32 bcrypt normaliz advapi32 user32 uuid)
endif()

# Phase 3.3.2-E C++ Git-object validator; cross-checked against Python.
add_executable(WTCNUP-CommunityGitV2Test EXCLUDE_FROM_ALL
    src/common.cpp src/zip.cpp src/community_submission_v2.cpp
    src/community_package_v2.cpp src/community_git_v2.cpp
    src/community_git_v2_test.cpp)
target_include_directories(WTCNUP-CommunityGitV2Test PRIVATE src)
target_compile_definitions(WTCNUP-CommunityGitV2Test PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 WINVER=0x0A00)
if(WIN32)
    target_link_libraries(WTCNUP-CommunityGitV2Test PRIVATE
        shell32 ole32 bcrypt normaliz advapi32 user32 uuid)
endif()

# Phase 3.3.2-E shared C++/Python schema v2 path vectors.
add_executable(WTCNUP-CommunityV2VectorsTest EXCLUDE_FROM_ALL
    src/common.cpp src/community_submission_v2.cpp src/community_v2_vectors_test.cpp)
target_include_directories(WTCNUP-CommunityV2VectorsTest PRIVATE src)
target_compile_definitions(WTCNUP-CommunityV2VectorsTest PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 WINVER=0x0A00)
if(WIN32)
    target_link_libraries(WTCNUP-CommunityV2VectorsTest PRIVATE
        shell32 ole32 bcrypt normaliz advapi32 user32 uuid)
endif()

# Phase 3.3.2-D C++ v2 ZIP builder/package verifier (reuses legacy ZipArchive).
add_executable(WTCNUP-CommunityPackageV2Test EXCLUDE_FROM_ALL
    src/common.cpp src/zip.cpp src/community_submission_v2.cpp
    src/community_package_v2.cpp src/community_package_v2_test.cpp)
target_include_directories(WTCNUP-CommunityPackageV2Test PRIVATE src)
target_compile_definitions(WTCNUP-CommunityPackageV2Test PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 WINVER=0x0A00)
if(WIN32)
    target_link_libraries(WTCNUP-CommunityPackageV2Test PRIVATE
        shell32 ole32 bcrypt normaliz advapi32 user32 uuid)
endif()

# P2.11 Community index install adapter test; no updater/UI integration.
add_executable(WTCNUP-CommunityIndexAdapterTest EXCLUDE_FROM_ALL
    src/common.cpp src/community_index.cpp src/community_index_adapter.cpp
    src/community_index_adapter_test.cpp)
target_include_directories(WTCNUP-CommunityIndexAdapterTest PRIVATE src)
target_compile_definitions(WTCNUP-CommunityIndexAdapterTest PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 WINVER=0x0A00)
target_link_libraries(WTCNUP-CommunityIndexAdapterTest PRIVATE
    shell32 ole32 winhttp bcrypt advapi32 user32 uuid)

# P2.12 shared C++/Python index vectors; fixture/vectors passed at runtime.
add_executable(WTCNUP-CommunitySharedVectorsTest EXCLUDE_FROM_ALL
    src/common.cpp src/community_index.cpp src/community_index_adapter.cpp
    src/community_shared_vectors_test.cpp)
target_include_directories(WTCNUP-CommunitySharedVectorsTest PRIVATE src)
target_compile_definitions(WTCNUP-CommunitySharedVectorsTest PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 WINVER=0x0A00)
target_link_libraries(WTCNUP-CommunitySharedVectorsTest PRIVATE
    shell32 ole32 winhttp bcrypt advapi32 user32 uuid)

# P2.13 C++ install-plan/SHA gate test; no game-directory install.
add_executable(WTCNUP-CommunityInstallPlanTest EXCLUDE_FROM_ALL
    src/common.cpp src/zip.cpp src/community_index.cpp src/community_index_adapter.cpp
    src/community_install_plan.cpp src/community_install_plan_test.cpp)
target_include_directories(WTCNUP-CommunityInstallPlanTest PRIVATE src)
target_compile_definitions(WTCNUP-CommunityInstallPlanTest PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 WINVER=0x0A00)
target_link_libraries(WTCNUP-CommunityInstallPlanTest PRIVATE
    shell32 ole32 winhttp bcrypt advapi32 user32 uuid)

# P2.14 local ExtractZip/InstallFiles regression; temp directories only.
add_executable(WTCNUP-CommunityInstallRegressionTest EXCLUDE_FROM_ALL
    src/common.cpp src/zip.cpp src/net.cpp src/system.cpp src/update.cpp
    src/community_install_regression_test.cpp)
target_include_directories(WTCNUP-CommunityInstallRegressionTest PRIVATE src)
target_compile_definitions(WTCNUP-CommunityInstallRegressionTest PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 WINVER=0x0A00)
target_link_libraries(WTCNUP-CommunityInstallRegressionTest PRIVATE
    shell32 ole32 shlwapi winhttp bcrypt advapi32 user32 uuid)

# P2.15 loopback download regression; no GitHub/credentials.
add_executable(WTCNUP-CommunityDownloadRegressionTest EXCLUDE_FROM_ALL
    src/common.cpp src/zip.cpp src/net.cpp src/system.cpp src/update.cpp
    src/community_download_regression_test.cpp)
target_include_directories(WTCNUP-CommunityDownloadRegressionTest PRIVATE src)
target_compile_definitions(WTCNUP-CommunityDownloadRegressionTest PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 WINVER=0x0A00)
target_link_libraries(WTCNUP-CommunityDownloadRegressionTest PRIVATE
    shell32 ole32 shlwapi winhttp bcrypt advapi32 user32 uuid ws2_32)

# P2.16 full local community E2E; loopback + temp dirs only.
add_executable(WTCNUP-CommunityE2ETest EXCLUDE_FROM_ALL
    src/common.cpp src/zip.cpp src/net.cpp src/system.cpp src/update.cpp
    src/community_index.cpp src/community_index_adapter.cpp src/community_install_plan.cpp
    src/community_e2e_test.cpp)
target_include_directories(WTCNUP-CommunityE2ETest PRIVATE src)
target_compile_definitions(WTCNUP-CommunityE2ETest PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 WINVER=0x0A00)
target_link_libraries(WTCNUP-CommunityE2ETest PRIVATE
    shell32 ole32 shlwapi winhttp bcrypt advapi32 user32 uuid ws2_32)

# P2.17 local installed-state persistence test; no Config/UI integration.
add_executable(WTCNUP-CommunityInstalledStateTest EXCLUDE_FROM_ALL
    src/common.cpp src/community_installed_state.cpp src/community_installed_state_test.cpp)
target_include_directories(WTCNUP-CommunityInstalledStateTest PRIVATE src)
target_compile_definitions(WTCNUP-CommunityInstalledStateTest PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 WINVER=0x0A00)
target_link_libraries(WTCNUP-CommunityInstalledStateTest PRIVATE
    shell32 ole32 winhttp bcrypt advapi32 user32 uuid)

# P2.18 index + installed-state flow test; no Config/UI/network.
add_executable(WTCNUP-CommunityStateFlowTest EXCLUDE_FROM_ALL
    src/common.cpp src/community_index.cpp src/community_index_adapter.cpp
    src/community_installed_state.cpp src/community_state_flow.cpp
    src/community_state_flow_test.cpp)
target_include_directories(WTCNUP-CommunityStateFlowTest PRIVATE src)
target_compile_definitions(WTCNUP-CommunityStateFlowTest PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 WINVER=0x0A00)
target_link_libraries(WTCNUP-CommunityStateFlowTest PRIVATE
    shell32 ole32 winhttp bcrypt advapi32 user32 uuid)

# P2.19 in-memory Config bridge test; no Config JSON/UI changes.
add_executable(WTCNUP-CommunityConfigBridgeTest EXCLUDE_FROM_ALL
    src/common.cpp src/community_installed_state.cpp src/community_config_bridge.cpp
    src/community_config_bridge_test.cpp)
target_include_directories(WTCNUP-CommunityConfigBridgeTest PRIVATE src)
target_compile_definitions(WTCNUP-CommunityConfigBridgeTest PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 WINVER=0x0A00)
target_link_libraries(WTCNUP-CommunityConfigBridgeTest PRIVATE
    shell32 ole32 winhttp bcrypt advapi32 user32 uuid)

# Mock-only executable: synthetic token and loopback server; no credential store.
add_executable(WTCNUP-CommunityMockTest EXCLUDE_FROM_ALL
    src/common.cpp src/net.cpp src/community.cpp src/community_submission_v2.cpp
    src/community_mock_test.cpp)
target_include_directories(WTCNUP-CommunityMockTest PRIVATE src)
target_compile_definitions(WTCNUP-CommunityMockTest PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 WINVER=0x0A00)
target_link_libraries(WTCNUP-CommunityMockTest PRIVATE
    shell32 ole32 winhttp bcrypt normaliz advapi32 user32 uuid)

# Phase 3.1 Community browse model: local mock data only, no network/UI dependency.
add_executable(WTCNUP-CommunityPageTest EXCLUDE_FROM_ALL
    src/common.cpp src/community_page.cpp src/community_index.cpp
    src/community_ed25519.cpp src/community_index_document.cpp
    src/community_index_signer.cpp src/community_index_signed.cpp
    src/community_page_test.cpp)
target_include_directories(WTCNUP-CommunityPageTest PRIVATE src)
target_compile_definitions(WTCNUP-CommunityPageTest PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 WINVER=0x0A00)
if(WIN32)
    target_link_libraries(WTCNUP-CommunityPageTest PRIVATE bcrypt normaliz advapi32)
endif()

