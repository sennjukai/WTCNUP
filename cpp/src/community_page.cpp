#include "community_page.h"

#include "community_index.h"

#include <algorithm>
#include <set>
#include <cwctype>

namespace wtu {
namespace {

std::wstring Lower(std::wstring value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](wchar_t ch) { return (wchar_t)std::towlower(ch); });
    return value;
}

CommunityProject MakeProject(std::wstring id, std::wstring name, std::wstring author,
                             std::wstring version, std::wstring summary, std::wstring changelog,
                             std::wstring status) {
    CommunityProject project;
    project.project_id = std::move(id);
    project.name = std::move(name);
    project.author = std::move(author);
    project.version = std::move(version);
    project.updated = L"索引未提供";
    project.status = std::move(status);
    project.summary = std::move(summary);
    project.changelog = std::move(changelog);
    project.supported_types = {L".csv", L".blk"};
    project.mock = true;
    project.files = {
        {L"lang/chinese.csv", L"示例大小", L"未提供"},
        {L"lang/localization.blk", L"示例大小", L"未提供"},
    };
    return project;
}

}  // namespace

CommunityPageModel::CommunityPageModel() {
    projects_ = {
        MakeProject(L"MOCK-PROJECT-001", L"汉化01", L"示例作者", L"1.0.0",
                    L"示例项目简介：东线战场的界面文本。",
                    L"本地 Mock 示例，仅用于验证社区浏览界面。", L"可用"),
        MakeProject(L"MOCK-PROJECT-002", L"汉化02", L"示例作者二", L"0.9.2",
                    L"示例项目简介：空战界面文本。",
                    L"本地 Mock 示例，不代表真实项目或发布状态。", L"可用"),
        MakeProject(L"MOCK-PROJECT-003", L"汉化03", L"示例作者", L"1.2.0",
                    L"示例项目简介：坦克乘员语音与提示。",
                    L"本地 Mock 示例，文件校验值未提供。", L"维护中"),
        MakeProject(L"MOCK-PROJECT-004", L"汉化04", L"示例作者三", L"0.4.0",
                    L"示例项目简介：地图名称与任务文本。",
                    L"本地 Mock 示例，仅用于长文本和列表测试。", L"可用"),
        MakeProject(L"MOCK-PROJECT-005", L"汉化05", L"示例作者二", L"2.0.0",
                    L"示例项目简介：综合界面文本。",
                    L"本地 Mock 示例，不能用于真实安装。", L"已归档"),
    };

    submissions_ = {
        {L"汉化01", L"1.0.0", CommunitySubmissionStatus::Draft, L"本地草稿", true, L"未提交",
         L"本地草稿，尚未提交。"},
        {L"汉化02", L"0.9.2", CommunitySubmissionStatus::Submitted, L"2026-11-20 12:00", true,
         L"2026-11-20 12:00", L"已提交，等待验证。"},
        {L"汉化03", L"1.2.0", CommunitySubmissionStatus::Validating, L"2026-11-21 09:30", true,
         L"2026-11-21 09:30", L"正在执行服务端验证。"},
        {L"汉化04", L"0.4.0", CommunitySubmissionStatus::ChangesRequested, L"2026-11-21 15:10", true,
         L"2026-11-21 15:10", L"需要补充 changelog。"},
        {L"汉化05", L"2.0.0", CommunitySubmissionStatus::Approved, L"2026-11-22 10:00", true,
         L"2026-11-22 10:00", L"审核已通过，尚未发布。"},
        {L"汉化05", L"2.0.1", CommunitySubmissionStatus::Published, L"2026-11-22 16:00", true,
         L"2026-11-22 16:00", L"已发布。"},
        {L"过期示例项目", L"0.1.0", CommunitySubmissionStatus::Rejected, L"2026-11-19 11:00", true,
         L"2026-11-19 11:00", L"未通过审核。"},
    };
    RebuildVisible();
}

bool CommunityPageModel::LoadSignedIndex(const std::wstring& index_path,
                                         const std::wstring& signature_path,
                                         const std::string& public_key_hex,
                                         std::wstring* error) {
    try {
        const CommunityIndex index = CommunityIndex::LoadSigned(index_path, signature_path, public_key_hex);
        ApplyPublishedIndex(index);
        return true;
    } catch (const Error& error_value) {
        if (error) *error = error_value.full_text();
        return false;
    }
}

void CommunityPageModel::UseLiveIndexOnly() {
    projects_.clear();
    submissions_.clear();
    data_source_ = CommunityDataSource::CommunityIndex;
    status_ = CommunityPageStatus::Normal;
    detail_open_ = false;
    visible_.clear();
    scroll_ = 0.0f;
    scroll_max_ = 0.0f;
}

void CommunityPageModel::ApplyPublishedIndex(const CommunityIndex& index) {
    std::vector<CommunityProject> projects;
    for (const CommunityIndexAuthor& author : index.authors()) {
        for (const CommunityIndexProject& project : author.projects) {
            for (const CommunityIndexVersion& version : project.versions) {
                if (version.status != L"published") continue;
                CommunityProject item;
                item.project_id = project.project_id;
                item.name = project.project_name;
                item.author = author.github_login.empty() ? author.display_name : author.github_login;
                item.version = version.translation_version;
                item.updated = version.published_at;
                item.status = L"可用";
                item.summary = version.description.empty() ? L"暂无简介" : version.description;
                item.changelog = version.changelog.empty() ? L"暂无更新说明"
                                                           : version.changelog;
                item.supported_types = {L".csv", L".blk"};
                item.mock = false;
                item.author_id = author.author_id;
                item.channel = version.channel;
                item.release_tag = version.release_tag;
                item.asset_name = version.asset_name;
                item.asset_sha256 = version.asset_sha256;
                item.asset_size = version.asset_size;
                projects.push_back(std::move(item));
            }
        }
    }
    projects_ = std::move(projects);
    RebuildVisible();
}

std::wstring CommunityPackageVersionSegment(const std::wstring& value) {
    std::wstring result;
    for (const wchar_t ch : value) {
        if ((ch >= L'a' && ch <= L'z') || (ch >= L'A' && ch <= L'Z') ||
            (ch >= L'0' && ch <= L'9') || ch == L'.' || ch == L'_' || ch == L'-') {
            result.push_back(ch);
        } else {
            result.push_back(L'_');
        }
    }
    return result.empty() ? std::wstring(L"submission") : result;
}

void CommunityPageModel::ApplyPublishedIndexFiltered(
    const CommunityIndex& index, const std::vector<std::wstring>& approved_package_paths) {
    std::set<std::wstring> approved(approved_package_paths.begin(), approved_package_paths.end());
    const auto corrupted = [](const std::wstring& value) {
        return value.find(L'?') != std::wstring::npos ||
               value.find(L'\uFFFD') != std::wstring::npos;
    };
    std::vector<CommunityProject> projects;
    for (const CommunityIndexAuthor& author : index.authors()) {
        for (const CommunityIndexProject& project : author.projects) {
            for (const CommunityIndexVersion& version : project.versions) {
                if (version.status != L"published") continue;
                if (corrupted(project.project_name) || corrupted(version.translation_version) ||
                    corrupted(version.game_version)) {
                    continue;
                }
                constexpr wchar_t kPrefix[] = L"community-";
                if (version.release_tag.rfind(kPrefix, 0) != 0) continue;
                const std::wstring uid = version.release_tag.substr(10);
                const std::wstring path = L"packages/" + uid + L"/" +
                                          CommunityPackageVersionSegment(
                                              version.translation_version) +
                                          L"/submission.zip";
                if (!approved.empty() && !approved.count(path)) continue;
                CommunityProject item;
                item.project_id = project.project_id;
                item.name = project.project_name;
                item.author = author.github_login.empty() ? author.display_name : author.github_login;
                item.version = version.translation_version;
                item.updated = version.published_at;
                item.status = L"可用";
                item.summary = version.description.empty() ? L"暂无简介" : version.description;
                item.changelog = version.changelog.empty() ? L"暂无更新说明"
                                                           : version.changelog;
                item.supported_types = {L".csv", L".blk"};
                item.mock = false;
                item.author_id = author.author_id;
                item.channel = version.channel;
                item.release_tag = version.release_tag;
                item.asset_name = version.asset_name;
                item.asset_sha256 = version.asset_sha256;
                item.asset_size = version.asset_size;
                projects.push_back(std::move(item));
            }
        }
    }
    projects_ = std::move(projects);
    RebuildVisible();
}

void CommunityPageModel::SetSection(CommunitySection section) {
    if (section_ == section) return;
    section_ = section;
    detail_open_ = false;
    scroll_ = 0.0f;
    scroll_max_ = 0.0f;
    RebuildVisible();
}

void CommunityPageModel::OpenSubmission() {
    section_ = CommunitySection::Submit;
    detail_open_ = false;
    scroll_ = 0.0f;
    scroll_max_ = 0.0f;
    visible_.clear();
}

void CommunityPageModel::CloseSubmission() { SetSection(CommunitySection::MySubmissions); }

void CommunityPageModel::SetSearch(std::wstring value) {
    search_ = std::move(value);
    scroll_ = 0.0f;
    scroll_max_ = 0.0f;
    RebuildVisible();
}

void CommunityPageModel::SetStatusFilter(CommunityStatusFilter filter) {
    status_filter_ = filter;
    scroll_ = 0.0f;
    scroll_max_ = 0.0f;
    RebuildVisible();
}

void CommunityPageModel::RebuildVisible() {
    visible_.clear();
    if (section_ != CommunitySection::Browse || status_ != CommunityPageStatus::Normal) return;
    const std::wstring query = Lower(search_);
    const wchar_t* required_status = nullptr;
    switch (status_filter_) {
        case CommunityStatusFilter::Available: required_status = L"可用"; break;
        case CommunityStatusFilter::Maintenance: required_status = L"维护中"; break;
        case CommunityStatusFilter::Archived: required_status = L"已归档"; break;
        case CommunityStatusFilter::All:
        default: break;
    }
    for (size_t i = 0; i < projects_.size(); ++i) {
        const CommunityProject& project = projects_[i];
        if (required_status && project.status != required_status) continue;
        if (query.empty() || Lower(project.name).find(query) != std::wstring::npos ||
            Lower(project.author).find(query) != std::wstring::npos ||
            Lower(project.project_id).find(query) != std::wstring::npos) {
            visible_.push_back(i);
        }
    }
}

std::vector<size_t> CommunityPageModel::VisibleProjectIndices() const { return visible_; }

bool CommunityPageModel::OpenProject(size_t project_index) {
    if (project_index >= projects_.size()) return false;
    if (status_ != CommunityPageStatus::Normal) return false;
    detail_index_ = project_index;
    detail_open_ = true;
    scroll_ = 0.0f;
    return true;
}

void CommunityPageModel::CloseDetail() {
    detail_open_ = false;
    scroll_ = 0.0f;
}

void CommunityPageModel::BeginRefresh() {
    status_ = CommunityPageStatus::Loading;
    detail_open_ = false;
    scroll_ = 0.0f;
    visible_.clear();
}

void CommunityPageModel::FinishRefresh() {
    status_ = CommunityPageStatus::Normal;
    RebuildVisible();
}

const wchar_t* CommunityPageModel::DataSourceLabel() const {
    switch (data_source_) {
        case CommunityDataSource::Local: return L"Local";
        case CommunityDataSource::CommunityIndex: return L"CommunityIndex";
        case CommunityDataSource::Mock:
        default: return L"Mock";
    }
}

std::wstring CommunityPageModel::SourceLabel() const {
    switch (data_source_) {
        case CommunityDataSource::Local:
            return L"本地数据（不代表真实社区）";
        case CommunityDataSource::CommunityIndex:
            return L"社区索引：GitHub 已签名索引";
        case CommunityDataSource::Mock:
        default:
            return L"本地 Mock 数据（不代表真实社区）";
    }
}

std::wstring CommunityPageModel::StatusMessage() const {
    switch (status_) {
        case CommunityPageStatus::Loading:
            return L"正在从 GitHub 加载社区索引…";
        case CommunityPageStatus::Empty:
            return L"社区索引中没有已发布项目。";
        case CommunityPageStatus::Error:
            return L"社区索引加载失败；请点击刷新重试。";
        case CommunityPageStatus::Offline:
            return L"无法连接 GitHub；请检查网络后刷新。";
        case CommunityPageStatus::Normal:
        default:
            return L"社区索引已加载。";
    }
}

const wchar_t* CommunityPageModel::SubmissionStatusLabel(CommunitySubmissionStatus status) {
    switch (status) {
        case CommunitySubmissionStatus::Draft: return L"Draft";
        case CommunitySubmissionStatus::Submitted: return L"Submitted";
        case CommunitySubmissionStatus::Validating: return L"Validating";
        case CommunitySubmissionStatus::ChangesRequested: return L"Changes Requested";
        case CommunitySubmissionStatus::Approved: return L"Approved";
        case CommunitySubmissionStatus::Published: return L"Published";
        case CommunitySubmissionStatus::Rejected: return L"Rejected";
    }
    return L"Unknown";
}

}  // namespace wtu
