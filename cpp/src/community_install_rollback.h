#pragma once

#include <string>

namespace wtu {

struct CommunityInstallSnapshot {
    std::wstring root;
    std::wstring game_path;
    std::wstring journal_path;
    bool valid = false;
};

// Captures only files that this community install can modify: source targets,
// files listed by the previous .cnmod_manifest.json, and the install markers.
bool CreateCommunityInstallSnapshot(const std::wstring& game_path,
                                    const std::wstring& source_root,
                                    CommunityInstallSnapshot& out,
                                    std::wstring* error = nullptr);

// Restores the snapshot and removes it on success. Safe to call after a
// successful install; the snapshot is retained until rollback is requested.
bool RollbackCommunityInstall(const std::wstring& snapshot_root,
                              std::wstring* error = nullptr);

std::wstring LastCommunityInstallSnapshotPath();

}  // namespace wtu
