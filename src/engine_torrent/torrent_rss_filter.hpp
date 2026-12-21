// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Clean-Room Torrent RSS Feed Parser & Filter
// Extracts <enclosure url="..."> and magnet:? links, applies include/exclude
// substring/glob filters, and tracks seen item IDs to prevent duplicate queues.
#pragma once

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace radium::torrent::rss {

struct RssFeedItem {
    std::string guid;
    std::string title;
    std::string url; // .torrent enclosure or magnet:? URI
};

struct RssFilterRule {
    std::vector<std::string> include_terms;
    std::vector<std::string> exclude_terms;
};

inline std::string LowerAscii(std::string_view sv) {
    std::string out(sv);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

inline std::string ExtractTagValue(std::string_view block, std::string_view tag) {
    const std::string open = "<" + std::string(tag) + ">";
    const std::string close = "</" + std::string(tag) + ">";
    const size_t p0 = block.find(open);
    if (p0 == std::string_view::npos) return {};
    const size_t start = p0 + open.size();
    const size_t p1 = block.find(close, start);
    if (p1 == std::string_view::npos) return {};
    std::string val(block.substr(start, p1 - start));
    // Strip CDATA wrapper if present
    if (val.rfind("<![CDATA[", 0) == 0 && val.size() >= 12 &&
        val.compare(val.size() - 3, 3, "]]>") == 0) {
        val = val.substr(9, val.size() - 12);
    }
    return val;
}

inline std::string ExtractEnclosureUrl(std::string_view block) {
    const size_t ep = block.find("<enclosure");
    if (ep == std::string_view::npos) return {};
    const size_t end = block.find('>', ep);
    const std::string_view tag = (end == std::string_view::npos) ? block.substr(ep) : block.substr(ep, end - ep);
    const size_t up = tag.find("url=");
    if (up == std::string_view::npos || up + 5 >= tag.size()) return {};
    const char quote = tag[up + 4];
    if (quote != '"' && quote != '\'') return {};
    const size_t qend = tag.find(quote, up + 5);
    if (qend == std::string_view::npos) return {};
    return std::string(tag.substr(up + 5, qend - (up + 5)));
}

inline std::vector<RssFeedItem> ParseRssFeed(std::string_view xml) {
    std::vector<RssFeedItem> items;
    size_t pos = 0;
    while (pos < xml.size()) {
        const size_t start = xml.find("<item", pos);
        if (start == std::string_view::npos) break;
        const size_t end = xml.find("</item>", start);
        if (end == std::string_view::npos) break;
        const std::string_view block = xml.substr(start, end - start + 7);
        pos = end + 7;

        RssFeedItem item;
        item.title = ExtractTagValue(block, "title");
        item.guid = ExtractTagValue(block, "guid");
        item.url = ExtractEnclosureUrl(block);
        if (item.url.empty()) {
            const std::string link = ExtractTagValue(block, "link");
            if (link.rfind("magnet:?", 0) == 0 || link.find(".torrent") != std::string::npos) {
                item.url = link;
            }
        }
        if (item.guid.empty()) item.guid = item.url;
        if (!item.url.empty() &&
            (item.url.rfind("magnet:?", 0) == 0 ||
             item.url.rfind("https://", 0) == 0 ||
             item.url.rfind("http://", 0) == 0)) {
            items.push_back(std::move(item));
        }
    }
    return items;
}

inline bool MatchesFilter(const RssFeedItem& item, const RssFilterRule& rule) {
    const std::string hay = LowerAscii(item.title);
    for (const auto& ex : rule.exclude_terms) {
        if (!ex.empty() && hay.find(LowerAscii(ex)) != std::string::npos) return false;
    }
    if (rule.include_terms.empty()) return true;
    for (const auto& inc : rule.include_terms) {
        if (!inc.empty() && hay.find(LowerAscii(inc)) != std::string::npos) return true;
    }
    return false;
}

inline std::vector<RssFeedItem> SelectNewMatchingItems(
    const std::vector<RssFeedItem>& items,
    const RssFilterRule& rule,
    std::unordered_set<std::string>& seen_guids) {
    std::vector<RssFeedItem> out;
    for (const auto& it : items) {
        if (it.guid.empty() || seen_guids.count(it.guid)) continue;
        if (!MatchesFilter(it, rule)) continue;
        seen_guids.insert(it.guid);
        out.push_back(it);
    }
    return out;
}

inline std::unordered_set<std::string> LoadSeenGuids(const std::filesystem::path& path) {
    std::unordered_set<std::string> out;
    std::ifstream ifs(path);
    std::string line;
    while (std::getline(ifs, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
        if (!line.empty()) out.insert(std::move(line));
    }
    return out;
}

inline bool SaveSeenGuids(const std::filesystem::path& path, const std::unordered_set<std::string>& seen) {
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) return false;
    for (const auto& g : seen) {
        ofs << g << '\n';
    }
    return ofs.good();
}

} // namespace radium::torrent::rss
