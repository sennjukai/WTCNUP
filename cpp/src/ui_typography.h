#pragma once

#include <dwrite.h>

namespace wtu {

// Central typography roles. Sizes are DIPs; Direct2D applies the existing
// render-target DPI once. Do not apply DPI scaling here.
enum class TextRole {
    PageTitle,
    SectionTitle,
    CardTitle,
    Body,
    Button,
    Navigation,
    Secondary,
    Status,
    Metadata,
    AppTitle,
};

constexpr float TextRoleSize(TextRole role) {
    switch (role) {
        case TextRole::PageTitle: return 22.0f;
        case TextRole::SectionTitle: return 15.0f;
        case TextRole::CardTitle: return 14.0f;
        case TextRole::Body: return 12.0f;
        case TextRole::Button: return 12.5f;
        case TextRole::Navigation: return 12.0f;
        case TextRole::Secondary: return 11.0f;
        case TextRole::Status: return 10.5f;
        case TextRole::Metadata: return 10.0f;
        case TextRole::AppTitle: return 13.0f;
    }
    return 11.5f;
}

constexpr DWRITE_FONT_WEIGHT TextRoleWeight(TextRole role) {
    switch (role) {
        case TextRole::PageTitle:
        case TextRole::SectionTitle:
        case TextRole::CardTitle:
        case TextRole::AppTitle:
            return DWRITE_FONT_WEIGHT_SEMI_BOLD;
        default:
            return DWRITE_FONT_WEIGHT_NORMAL;
    }
}

}  // namespace wtu
