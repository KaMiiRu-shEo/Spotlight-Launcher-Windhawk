// 拼音核心独立测试程序（不依赖 Windows API，只使用标准 C++17）。
// 运行方式：
//   不带参数       运行内置自检
//   --fixtures 路径 读取任务 03 提供的 UTF-8 无 BOM TSV 夹具（固定表头见下）
//   --benchmark 路径 运行任务 08 固定数据性能基准，并把逐查询原始数据写入指定 UTF-8 TSV
// 由 tests/run_core_tests.ps1 抽取 spotlight-launcher.wh.cpp 中 PINYIN CORE、
// APP SEARCH MERGE 与 APP DIRECT MATCH 标记之间的真实生产代码后编译。
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include "pinyin_core_extracted.inc"
#include "app_search_merge_extracted.inc"
#include "app_direct_match_extracted.inc"

namespace {

std::wstring DecodeUtf8(const std::string& s) {
    std::wstring out;
    size_t i = 0;
    while (i < s.size()) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        uint32_t cp = 0;
        size_t need = 0;
        if (c < 0x80) {
            cp = c;
            need = 0;
        } else if ((c & 0xE0) == 0xC0) {
            cp = c & 0x1F;
            need = 1;
        } else if ((c & 0xF0) == 0xE0) {
            cp = c & 0x0F;
            need = 2;
        } else if ((c & 0xF8) == 0xF0) {
            cp = c & 0x07;
            need = 3;
        } else {
            out.push_back(static_cast<wchar_t>(0xFFFD));
            ++i;
            continue;
        }
        if (need > 0 && i + need >= s.size()) {
            out.push_back(static_cast<wchar_t>(0xFFFD));
            break;
        }
        bool ok = true;
        for (size_t k = 1; k <= need; ++k) {
            const unsigned char cc = static_cast<unsigned char>(s[i + k]);
            if ((cc & 0xC0) != 0x80) {
                ok = false;
                break;
            }
            cp = (cp << 6) | (cc & 0x3F);
        }
        if (!ok) {
            out.push_back(static_cast<wchar_t>(0xFFFD));
            ++i;
            continue;
        }
        i += need + 1;
        if (cp <= 0xFFFF) {
            out.push_back(static_cast<wchar_t>(cp));
        } else {
            cp -= 0x10000;
            out.push_back(static_cast<wchar_t>(0xD800 + (cp >> 10)));
            out.push_back(static_cast<wchar_t>(0xDC00 + (cp & 0x3FF)));
        }
    }
    return out;
}

std::wstring W(const char* utf8) {
    return DecodeUtf8(std::string(utf8));
}

// 把 UTF-16 字符串编码为 UTF-8（仅测试诊断与高亮片段比对使用）。
std::string EncodeUtf8(const std::wstring& s) {
    std::string out;
    size_t i = 0;
    while (i < s.size()) {
        uint32_t cp = static_cast<uint32_t>(s[i]);
        if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < s.size()) {
            const uint32_t lo = static_cast<uint32_t>(s[i + 1]);
            if (lo >= 0xDC00 && lo <= 0xDFFF) {
                cp = 0x10000u + ((cp - 0xD800u) << 10) + (lo - 0xDC00u);
                ++i;
            }
        }
        ++i;
        if (cp < 0x80) {
            out.push_back(static_cast<char>(cp));
        } else if (cp < 0x800) {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp < 0x10000) {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }
    return out;
}

std::string ExpectedText(bool expectMatch, const std::string& expectAtStart,
                         const std::string& expectStart, const std::string& expectEnd) {
    if (!expectMatch) return "match=no at_start=- span=-";
    return "match=yes at_start=" + expectAtStart + " span=" + expectStart + "-" + expectEnd;
}

std::string ActualText(const PinyinCore::Match& m) {
    if (!m.matched) return "match=no at_start=no span=-";
    char span[64] = {};
    std::snprintf(span, sizeof(span), "%llu-%llu",
                  static_cast<unsigned long long>(m.start),
                  static_cast<unsigned long long>(m.end));
    return std::string("match=yes at_start=") + (m.atStart ? "yes" : "no") + " span=" + span;
}

struct SelfCase {
    const char* id;
    const char* nameUtf8;
    const char* queryUtf8;
    bool expectMatch;
    bool expectAtStart;
    size_t start;
    size_t end;
};

bool ParseSize(const std::string& s, size_t& out) {
    if (s.empty()) return false;
    size_t value = 0;
    for (const char c : s) {
        if (c < '0' || c > '9') return false;
        value = value * 10 + static_cast<size_t>(c - '0');
    }
    out = value;
    return true;
}

int RunSelfTests() {
    static const SelfCase cases[] = {
        {"weixin_full", "微信", "weixin", true, true, 0, 2},
        {"weixin_initials", "微信", "wx", true, true, 0, 2},
        {"weixin_mixed_full_then_initial", "微信", "weix", true, true, 0, 2},
        {"weixin_mixed_initial_then_full", "微信", "wxin", true, true, 0, 2},
        {"weixin_straight_quote", "微信", "wei'xin", true, true, 0, 2},
        {"weixin_mixed_quote", "微信", "w'xin", true, true, 0, 2},
        {"weixin_curly_quote", "微信", "wei\u2019xin", true, true, 0, 2},
        {"weixin_uppercase", "微信", "WEI'XIN", true, true, 0, 2},
        {"weixin_middle_full", "打开微信", "weixin", true, false, 2, 4},
        {"weixin_middle_initials", "打开微信", "wx", true, false, 2, 4},
        {"chongqing_chong", "重庆", "chongqing", true, true, 0, 2},
        {"chongqing_cq", "重庆", "cq", true, true, 0, 2},
        {"chongqing_zhong", "重庆", "zhongqing", true, true, 0, 2},
        {"chongqing_zq", "重庆", "zq", true, true, 0, 2},
        {"yinyue_yue", "音乐", "yinyue", true, true, 0, 2},
        {"yinyue_le", "音乐", "yinle", true, true, 0, 2},
        {"yinyue_initials", "音乐", "yy", true, true, 0, 2},
        {"yinhang_hang", "银行", "yinhang", true, true, 0, 2},
        {"yinhang_xing", "银行", "yinxing", true, true, 0, 2},
        {"nv_v", "女", "nv", true, true, 0, 1},
        {"nv_umlaut", "女", "n\u00FC", true, true, 0, 1},
        {"nv_umlaut_upper", "女", "N\u00DC", true, true, 0, 1},
        {"single_letter_first", "微信", "w", true, true, 0, 1},
        {"single_letter_second", "微信", "x", true, false, 1, 2},
        {"latin_and_space_separator", "App 微信", "weixin", true, false, 4, 6},
        {"non_han_breaks_pinyin", "微A信", "weixin", false, false, 0, 0},
        {"wrong_half_syllable", "微信", "weixi", false, false, 0, 0},
        {"wrong_space", "微信", "wei xin", false, false, 0, 0},
        {"wrong_digit", "微信", "wei1xin", false, false, 0, 0},
        {"wrong_tone_mark", "微信", "w\u0113ix\u00ECn", false, false, 0, 0},
        {"wrong_leading_quote", "微信", "'weixin", false, false, 0, 0},
        {"wrong_trailing_quote", "微信", "weixin'", false, false, 0, 0},
        {"wrong_double_quote", "微信", "wei''xin", false, false, 0, 0},
        {"wrong_curly_leading", "微信", "\u2019weixin", false, false, 0, 0},
        {"wrong_empty", "微信", "", false, false, 0, 0},
        {"wrong_u_for_umlaut", "女", "nu", false, false, 0, 0},
        {"wrong_latin_name", "App 微信", "app", false, false, 0, 0},
        {"wrong_quote_across_separator", "微A信", "wei'xin", false, false, 0, 0},
    };

    int total = 0;
    int passed = 0;
    int failed = 0;
    for (const SelfCase& tc : cases) {
        ++total;
        const PinyinCore::Match m = PinyinCore::MatchName(W(tc.nameUtf8), W(tc.queryUtf8));
        bool ok = (m.matched == tc.expectMatch);
        if (ok && tc.expectMatch) {
            ok = (m.atStart == tc.expectAtStart && m.start == tc.start && m.end == tc.end);
            const std::wstring expectText = W(tc.nameUtf8);
            const std::wstring slice = expectText.substr(tc.start, tc.end - tc.start);
            ok = ok && (m.text == slice);
        }
        if (!tc.expectMatch) {
            ok = ok && m.text.empty() && m.start == 0 && m.end == 0;
        }
        if (ok) {
            ++passed;
        } else {
            ++failed;
            const std::string exp = ExpectedText(tc.expectMatch, tc.expectAtStart ? "yes" : "no",
                                                 std::to_string(tc.start), std::to_string(tc.end));
            std::printf("FAIL %s expected[%s] actual[%s]\n", tc.id, exp.c_str(),
                        ActualText(m).c_str());
        }
    }
    std::printf("cases=%d passed=%d failed=%d\n", total, passed, failed);
    return failed == 0 ? 0 : 1;
}

std::string StripCr(std::string s) {
    while (!s.empty() && (s.back() == '\r' || s.back() == '\n')) s.pop_back();
    return s;
}

int RunFixtures(const char* path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        std::printf("ERROR: fixture file not found or unreadable: %s\n", path);
        return 2;
    }
    std::string header;
    if (!std::getline(in, header)) {
        std::printf("ERROR: fixture file is empty: %s\n", path);
        return 2;
    }
    header = StripCr(header);
    if (header.size() >= 3 && static_cast<unsigned char>(header[0]) == 0xEF &&
        static_cast<unsigned char>(header[1]) == 0xBB &&
        static_cast<unsigned char>(header[2]) == 0xBF) {
        header.erase(0, 3);
    }
    const std::string expectedHeader =
        "case_id\tname\tquery\texpect_match\texpect_at_start\thighlight_start\thighlight_end\tnote";
    if (header != expectedHeader) {
        std::printf("ERROR: invalid fixture header in %s\n", path);
        return 2;
    }

    int total = 0;
    int passed = 0;
    int failed = 0;
    std::string line;
    while (std::getline(in, line)) {
        line = StripCr(line);
        if (line.empty()) continue;
        ++total;

        // 按前 7 个制表符切分，剩余部分作为 note（允许 note 内含制表符）。
        std::vector<std::string> f;
        size_t pos = 0;
        for (int i = 0; i < 7; ++i) {
            const size_t t = line.find('\t', pos);
            if (t == std::string::npos) {
                f.push_back(line.substr(pos));
                pos = line.size();
                break;
            }
            f.push_back(line.substr(pos, t - pos));
            pos = t + 1;
        }
        f.push_back(pos <= line.size() ? line.substr(pos) : std::string());
        const std::string caseId = f.empty() ? std::string("(empty)") : f[0];

        if (f.size() < 8 || f[0].empty()) {
            ++failed;
            std::printf("FAIL %s expected[8-column TSV row] actual[malformed row]\n",
                        caseId.c_str());
            continue;
        }
        const std::wstring name = DecodeUtf8(f[1]);
        const std::wstring query = DecodeUtf8(f[2]);
        const std::string expectMatch = f[3];
        const std::string expectAtStart = f[4];
        const std::string expectStart = f[5];
        const std::string expectEnd = f[6];

        const PinyinCore::Match m = PinyinCore::MatchName(name, query);

        bool ok = false;
        std::string expectedDesc;
        if (expectMatch == "yes") {
            size_t es = 0, ee = 0;
            const bool atOk = (expectAtStart == "yes" || expectAtStart == "no");
            const bool spanOk = ParseSize(expectStart, es) && ParseSize(expectEnd, ee) && es <= ee;
            expectedDesc = ExpectedText(true, expectAtStart, expectStart, expectEnd);
            if (atOk && spanOk) {
                const bool expAt = (expectAtStart == "yes");
                ok = m.matched && m.atStart == expAt && m.start == es && m.end == ee;
            }
        } else if (expectMatch == "no") {
            expectedDesc = "match=no at_start=- span=-";
            const bool schemaOk = (expectAtStart == "-" && expectStart == "-" && expectEnd == "-");
            ok = schemaOk && !m.matched;
        } else {
            expectedDesc = "valid expect_match yes/no";
        }

        if (ok) {
            ++passed;
            std::printf("PASS %s\n", caseId.c_str());
        } else {
            ++failed;
            std::printf("FAIL %s expected[%s] actual[%s]\n", caseId.c_str(), expectedDesc.c_str(),
                        ActualText(m).c_str());
        }
    }
    std::printf("cases=%d passed=%d failed=%d\n", total, passed, failed);
    return failed == 0 ? 0 : 1;
}

// ===== 任务 05：应用搜索合并逻辑用例（真实抽取的 APP SEARCH MERGE + PINYIN CORE） =====

std::vector<std::string> SplitBy(const std::string& s, char sep) {
    std::vector<std::string> out;
    if (s.empty()) return out;
    size_t pos = 0;
    while (true) {
        const size_t t = s.find(sep, pos);
        if (t == std::string::npos) {
            out.push_back(s.substr(pos));
            break;
        }
        out.push_back(s.substr(pos, t - pos));
        pos = t + 1;
    }
    return out;
}

bool ParseIntStrict(const std::string& s, int& out) {
    if (s.empty()) return false;
    long value = 0;
    for (const char c : s) {
        if (c < '0' || c > '9') return false;
        value = value * 10 + (c - '0');
        if (value > 1000000000L) return false;
    }
    out = static_cast<int>(value);
    return true;
}

// 测试里的 folded：仅把 ASCII 大写转小写，汉字等其它字符保持原样（与生产 1:1 折叠一致）。
std::wstring FoldAsciiLower(const std::wstring& s) {
    std::wstring out = s;
    for (wchar_t& c : out) {
        if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c + (L'a' - L'A'));
    }
    return out;
}

struct AppSearchTestApp {
    int index = -1;
    std::wstring name;
    std::wstring identity;
    int baseScore = 0;
    PinyinCore::NameUnits units;  // 模拟建索引时一次算好
};

const AppSearchTestApp* FindTestApp(const std::vector<AppSearchTestApp>& apps, int index) {
    for (const auto& a : apps) {
        if (a.index == index) return &a;
    }
    return nullptr;
}

int RunAppSearchCases(const char* path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        std::printf("ERROR: app-search case file not found or unreadable: %s\n", path);
        return 2;
    }
    std::string header;
    if (!std::getline(in, header)) {
        std::printf("ERROR: app-search case file is empty: %s\n", path);
        return 2;
    }
    header = StripCr(header);
    if (header.size() >= 3 && static_cast<unsigned char>(header[0]) == 0xEF &&
        static_cast<unsigned char>(header[1]) == 0xBB &&
        static_cast<unsigned char>(header[2]) == 0xBF) {
        header.erase(0, 3);
    }
    const std::string expectedHeader =
        "case_id\tapps\tdirect\tcandidates\tmax_rows\texpect_rows\tnote";
    if (header != expectedHeader) {
        std::printf("ERROR: invalid app-search header in %s\n", path);
        return 2;
    }

    int total = 0;
    int passed = 0;
    int failed = 0;
    std::string line;
    while (std::getline(in, line)) {
        line = StripCr(line);
        if (line.empty()) continue;
        ++total;

        std::vector<std::string> f;
        size_t pos = 0;
        for (int i = 0; i < 6; ++i) {
            const size_t t = line.find('\t', pos);
            if (t == std::string::npos) {
                f.push_back(line.substr(pos));
                pos = line.size();
                break;
            }
            f.push_back(line.substr(pos, t - pos));
            pos = t + 1;
        }
        f.push_back(pos <= line.size() ? line.substr(pos) : std::string());
        const std::string caseId = f.empty() ? std::string("(empty)") : f[0];
        if (f.size() < 7 || f[0].empty()) {
            ++failed;
            std::printf("FAIL %s expected[7-column TSV row] actual[malformed row]\n",
                        caseId.c_str());
            continue;
        }

        bool ok = true;
        std::string actual;

        // 1) 解析应用：appIndex|name|identity|baseScore
        std::vector<AppSearchTestApp> apps;
        for (const std::string& tok : SplitBy(f[1], ';')) {
            const std::vector<std::string> a = SplitBy(tok, '|');
            int idx = -1, base = 0;
            if (a.size() != 4 || !ParseIntStrict(a[0], idx) || !ParseIntStrict(a[3], base)) {
                ok = false;
                break;
            }
            AppSearchTestApp app;
            app.index = idx;
            app.name = DecodeUtf8(a[1]);
            app.identity = DecodeUtf8(a[2]);
            app.baseScore = base;
            app.units = PinyinCore::BuildNameUnits(app.name);  // 建索引时一次算好
            apps.push_back(std::move(app));
        }
        if (apps.empty()) ok = false;

        // 2) 解析原名直接命中列表（保持给定顺序）
        std::vector<AppSearchMerge::DirectApp> direct;
        if (ok && !f[2].empty() && f[2] != "-") {
            for (const std::string& tok : SplitBy(f[2], ';')) {
                int idx = -1;
                const AppSearchTestApp* app =
                    ParseIntStrict(tok, idx) ? FindTestApp(apps, idx) : nullptr;
                if (!app) {
                    ok = false;
                    break;
                }
                AppSearchMerge::DirectApp d;
                d.app = app->index;
                d.identity = app->identity;
                direct.push_back(std::move(d));
            }
        }

        // 3) 解析拼音候选：appIndex|query，用真实核心对预计算单元匹配得到命中区间
        std::vector<AppSearchMerge::PinyinCandidate> candidates;
        if (ok && !f[3].empty() && f[3] != "-") {
            for (const std::string& tok : SplitBy(f[3], ';')) {
                const std::vector<std::string> c = SplitBy(tok, '|');
                int idx = -1;
                const AppSearchTestApp* app =
                    c.size() == 2 && ParseIntStrict(c[0], idx) ? FindTestApp(apps, idx) : nullptr;
                if (!app) {
                    ok = false;
                    break;
                }
                const std::wstring query = DecodeUtf8(c[1]);
                const PinyinCore::Match m =
                    PinyinCore::MatchNameWithUnits(app->name, app->units, query);
                if (!m.matched) continue;
                AppSearchMerge::PinyinCandidate pc;
                pc.app = app->index;
                pc.identity = app->identity;
                pc.folded = FoldAsciiLower(app->name);
                pc.baseScore = app->baseScore;
                pc.atStart = m.atStart;
                pc.start = m.start;
                pc.end = m.end;
                pc.nameLength = app->name.size();
                candidates.push_back(std::move(pc));
            }
        }

        int maxRows = 0;
        if (ok && !ParseIntStrict(f[4], maxRows)) ok = false;

        // 4) 调用真实抽取的合并逻辑，生成实际结果与高亮片段
        if (ok) {
            const std::vector<AppSearchMerge::MergedRow> rows =
                AppSearchMerge::MergeAppRows(direct, candidates, maxRows);
            std::string joined;
            for (const auto& row : rows) {
                std::string token;
                if (!row.pinyin) {
                    token = "D" + std::to_string(row.directIndex) + ":" +
                            std::to_string(row.app);
                } else {
                    const AppSearchTestApp* app = FindTestApp(apps, row.app);
                    if (!app ||
                        !AppSearchMerge::ValidHighlightRange(row.pinyinStart, row.pinyinEnd,
                                                             app->name.size())) {
                        token = "P:" + std::to_string(row.app) + ":invalid";
                    } else {
                        const std::wstring slice =
                            app->name.substr(row.pinyinStart, row.pinyinEnd - row.pinyinStart);
                        token = "P:" + std::to_string(row.app) + ":" +
                                std::to_string(row.pinyinStart) + "-" +
                                std::to_string(row.pinyinEnd) + ":" + EncodeUtf8(slice);
                    }
                }
                if (!joined.empty()) joined += ";";
                joined += token;
            }
            actual = joined;
        }

        std::string expected = f[5];
        if (expected == "-") expected.clear();
        if (ok && actual == expected) {
            ++passed;
            std::printf("PASS %s\n", caseId.c_str());
        } else {
            ++failed;
            std::printf("FAIL %s expected[%s] actual[%s]\n", caseId.c_str(),
                        ok ? expected.c_str() : "<malformed row>", actual.c_str());
        }
    }
    std::printf("cases=%d passed=%d failed=%d\n", total, passed, failed);
    return failed == 0 ? 0 : 1;
}

// ===== 任务 08：固定数据性能基准（只存在于测试程序，不进入生产界面） =====
// 口径：
// - 数据集固定生成：1,000 个合成应用名（1–8 个汉字，覆盖简体、繁体、多音字，并混入少量中英混排/含空格名称），
//   不读取本机已安装应用；同一份生成规则每次得到完全相同的数据（输出 names_hash 供复跑核对）。
// - 索引（含每个应用显示名的 PinyinCore::NameUnits）在预热前一次建好并计时输出，但不计入任何单次查询耗时。
// - 关闭路径：原应用直接匹配（生产 WoxFuzzyMatch 逐应用打分 + 按分数/折叠名排序 + 默认 maxRows=8 截断）。
// - 开启路径：同一份原直接匹配 + 生产 PinyinCore::MatchNameWithUnits（使用已建好的码点单元）筛选候选 +
//   生产 AppSearchMerge::MergeAppRows 合并/去重/排序/截断；测的是这条“合并路径”的总耗时。
// - 先预热 2 轮（全部查询、两条路径各跑一遍，不计时），再测 5 轮；每轮跑全部查询，两条路径各记录每次耗时。
// - 对每条查询取 5 轮中位数；再对 79 条查询的逐查询中位数取中位数，得到两条路径的整体中位数。
// - 判定：整体中位增量 <= 5 ms、逐查询中位增量最大值 <= 5 ms、开启路径所有单次测量最大值 <= 16 ms。

constexpr size_t kBenchAppCount = 1000;
constexpr int kBenchWarmupRounds = 2;
constexpr int kBenchMeasuredRounds = 5;
constexpr int kBenchMaxRows = 8;  // 生产默认 Behavior.MaxResults
constexpr double kThresholdMedianDeltaMs = 5.0;
constexpr double kThresholdMaxQueryDeltaMs = 5.0;
constexpr double kThresholdMaxSingleOnMs = 16.0;

struct BenchApp {
    std::wstring name;
    std::wstring folded;  // 与生产 FoldString 对 ASCII/汉字的结果一致（ASCII 大写转小写）
    std::wstring id;      // 合成身份，供合并逻辑按身份去重
    PinyinCore::NameUnits units;
};

struct BenchQuery {
    const char* id;
    const char* category;
    const char* utf8;
};

// 固定 79 条查询：覆盖完整全拼、每字首字母、全拼首字母混排、' 与 ’ 分隔、单字母、大小写混写、
// 多音字不同读法、不匹配和非法查询。
const BenchQuery kBenchQueries[] = {
    {"Q001", "full_pinyin", "weixin"},
    {"Q002", "full_pinyin", "zhifubao"},
    {"Q003", "full_pinyin", "jishiben"},
    {"Q004", "full_pinyin", "jisuanqi"},
    {"Q005", "full_pinyin", "yinyuebofangqi"},
    {"Q006", "full_pinyin", "tupianchakanqi"},
    {"Q007", "full_pinyin", "wenjianguanliqi"},
    {"Q008", "full_pinyin", "kongzhimianban"},
    {"Q009", "full_pinyin", "dianziyoujian"},
    {"Q010", "full_pinyin", "jietugongju"},
    {"Q011", "full_pinyin", "minglingtishifu"},
    {"Q012", "full_pinyin", "yasuogongju"},
    {"Q013", "full_pinyin", "fanyicidian"},
    {"Q014", "full_pinyin", "baiduwangpan"},
    {"Q015", "full_pinyin", "tengxunhuiyi"},
    {"Q016", "full_pinyin", "wangyiyunyinyue"},
    {"Q017", "initials", "wx"},
    {"Q018", "initials", "zfb"},
    {"Q019", "initials", "jsb"},
    {"Q020", "initials", "kzmb"},
    {"Q021", "initials", "dzyj"},
    {"Q022", "initials", "jtgj"},
    {"Q023", "initials", "ysgj"},
    {"Q024", "initials", "fycd"},
    {"Q025", "initials", "bdwp"},
    {"Q026", "initials", "txhy"},
    {"Q027", "mixed", "weix"},
    {"Q028", "mixed", "wxin"},
    {"Q029", "mixed", "zhifb"},
    {"Q030", "mixed", "jisb"},
    {"Q031", "mixed", "jsuanq"},
    {"Q032", "mixed", "yinyueb"},
    {"Q033", "mixed", "wenjglq"},
    {"Q034", "mixed", "wangyyy"},
    {"Q035", "quote", "wei'xin"},
    {"Q036", "quote", "zhi'fu'bao"},
    {"Q037", "quote", "ji'suan'qi"},
    {"Q038", "quote", "wang'yi'yun'yin'yue"},
    {"Q039", "quote", "wei\u2019xin"},
    {"Q040", "quote", "ri\u2019li"},
    {"Q041", "quote", "tu\u2019pian\u2019cha\u2019kan\u2019qi"},
    {"Q042", "quote", "w'xin"},
    {"Q043", "single_letter", "w"},
    {"Q044", "single_letter", "j"},
    {"Q045", "single_letter", "y"},
    {"Q046", "single_letter", "t"},
    {"Q047", "single_letter", "b"},
    {"Q048", "mixed_case", "WEIXIN"},
    {"Q049", "mixed_case", "WeiXin"},
    {"Q050", "mixed_case", "ZFB"},
    {"Q051", "mixed_case", "JiShiBen"},
    {"Q052", "mixed_case", "YYBFQ"},
    {"Q053", "mixed_case", "wEiXin"},
    {"Q054", "polyphone", "chongqing"},
    {"Q055", "polyphone", "zhongqing"},
    {"Q056", "polyphone", "cq"},
    {"Q057", "polyphone", "zq"},
    {"Q058", "polyphone", "yinyue"},
    {"Q059", "polyphone", "yinle"},
    {"Q060", "polyphone", "yinhang"},
    {"Q061", "polyphone", "yinxing"},
    {"Q062", "polyphone", "changsha"},
    {"Q063", "polyphone", "zhangsha"},
    {"Q064", "polyphone", "xiamen"},
    {"Q065", "polyphone", "shamen"},
    {"Q066", "no_match", "vvvvvv"},
    {"Q067", "no_match", "vvv"},
    {"Q068", "no_match", "qqqqqq"},
    {"Q069", "no_match", "zzzzzzzz"},
    {"Q070", "invalid", ""},
    {"Q071", "invalid", "wei xin"},
    {"Q072", "invalid", "wei1xin"},
    {"Q073", "invalid", "w\u0113ix\u00ECn"},
    {"Q074", "invalid", "'weixin"},
    {"Q075", "invalid", "weixin'"},
    {"Q076", "invalid", "wei''xin"},
    {"Q077", "invalid", "wei-xin"},
    {"Q078", "invalid", "wei_xin"},
    {"Q079", "invalid", "wei\u4FE1"},
};

// 固定锚点应用名：覆盖真实常见简体、繁体、多音字、中英混排/含空格和单字名称。
const char* const kAnchorsSimp[] = {
    "微信", "支付宝", "记事本", "计算器", "音乐播放器", "图片查看器",
    "文件管理器", "控制面板", "电子邮件", "日历", "地图", "天气",
    "相机", "截图工具", "输入法", "命令提示符", "压缩工具", "翻译词典",
    "百度网盘", "腾讯会议", "网易云音乐", "办公文档", "表格", "演示文稿",
    "游戏平台", "安全卫士", "驱动更新", "系统清理", "下载助手", "终端",
    "应用商店", "云笔记", "阅读器", "聊天助手", "直播", "视频剪辑",
};
const char* const kAnchorsTrad[] = {
    "郵件", "日曆", "地圖", "天氣", "相機", "截圖工具", "輸入法", "終端機",
    "壓縮工具", "閱讀器", "翻譯辭典", "雲端硬碟", "辦公文件", "簡報", "遊戲平臺",
    "應用商店", "系統清理", "驅動更新", "檔案管理",
};
const char* const kAnchorsPoly[] = {
    "重庆", "长沙", "厦门", "银行", "长城", "朝阳", "西藏", "传说",
    "数学", "便宜", "朝阳公园", "重庆银行", "长沙音乐厅", "长乐", "厦门航空",
};
const char* const kAnchorsMixed[] = {
    "微信 App", "支付宝 HD", "WPS 表格", "百度 NetDisk", "腾讯 QQ",
    "网易 Cloud Music", "钉钉 DingTalk", "飞书 Lark", "印象笔记 Evernote",
    "百度地图 Pro", "腾讯视频 VIP", "搜狗 输入法", "系统 Terminal", "邮件 Mail",
    "音乐 Player", "相机 Lite",
};
const char* const kAnchorsSingle[] = {"微", "信", "云", "邮", "乐", "龙", "图", "书"};

// 生成其余合成名称用的字符池（均为汉字；包含简繁体和多音字常用字）。
const char* const kPoolSimpUtf8 =
    "微信支付宝记事件数器音乐播放图片查看文管理控制面板电子邮件日历地天气相机截工具输入命令"
    "提示符压缩翻译词典百度网盘腾讯会议易云办公档格演示稿游戏平台安全卫士驱动更新系统清"
    "下载助手终端应用商店笔阅读聊直播视频剪辑设置菜单窗口搜索启动恢复备份同步远程桌错误"
    "日志监视硬件温度显卡声网络连接蓝牙打印扫描摄像头语音识别拍照录屏小部件预报";
const char* const kPoolTradUtf8 =
    "郵件日曆地圖天氣相機截圖工具輸入法終端壓縮翻譯辭典網盤雲端辦公檔案表格簡報演示遊戲"
    "平臺安全衛士驅動更新系統清理下載助手應用商店閱讀器聊天直播視頻剪輯設定選單視窗搜尋"
    "啟動備份同步遠端桌面錯誤日誌監視硬體溫度顯示卡聲網路連線藍牙列印掃描攝像頭語音識別"
    "拍照錄影小工具預報";
const char* const kPoolPolyUtf8 =
    "重庆长沙银行乐音厦门朝藏传说数学便宜降强调参差都单区还盛兴华曲奇查解朴员读度恶干更"
    "冠观好号会几假间将教结尽卷看空累蒙模难宁弄排期亲圈任塞散扫色少折舍省识似熟属宿汤提"
    "帖通吐瓦为委系吓鲜相削校血压咽要钥应语载脏择扎粘涨正只中种转幢仔";

struct DatasetStats {
    int simpAnchors = 0;
    int tradAnchors = 0;
    int polyAnchors = 0;
    int mixedAnchors = 0;
    int singleAnchors = 0;
    int generatedSimp = 0;
    int generatedTrad = 0;
    int generatedPoly = 0;
    int mixedNames = 0;
    int hanMin = 100;
    int hanMax = 0;
    int polyCharNames = 0;
};

bool IsHanChar(wchar_t c) {
    const uint32_t u = static_cast<uint32_t>(c);
    return u >= 0x4E00u && u <= 0x9FFFu;
}

int CountHan(const std::wstring& s) {
    int n = 0;
    for (const wchar_t c : s) {
        if (IsHanChar(c)) ++n;
    }
    return n;
}

bool HasNonHanVisible(const std::wstring& s) {
    for (const wchar_t c : s) {
        if (c == L' ' || (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z')) return true;
    }
    return false;
}

std::vector<std::wstring> DecodeCharPool(const char* utf8) {
    const std::wstring all = DecodeUtf8(std::string(utf8));
    std::vector<std::wstring> chars;
    chars.reserve(all.size());
    for (const wchar_t c : all) chars.emplace_back(1, c);
    return chars;
}

std::wstring PickFromPool(const std::vector<std::wstring>& pool, size_t base, size_t salt) {
    const size_t i = (base * 31u + salt * 17u + 7u) % pool.size();
    return pool[i];
}

struct BenchDataset {
    std::vector<BenchApp> apps;
    std::vector<BenchQuery> queries;
    std::vector<std::wstring> queryTexts;
    DatasetStats stats;
    uint64_t namesHash = 0;
    uint64_t queriesHash = 0;
};

uint64_t Fnv1aUpdate(uint64_t h, const std::string& bytes) {
    for (const unsigned char c : bytes) {
        h ^= static_cast<uint64_t>(c);
        h *= 1099511628211ULL;
    }
    return h;
}

BenchDataset BuildBenchmarkDataset() {
    BenchDataset ds;

    // 1) 先放入固定锚点名称（去重并保持固定顺序）。
    std::vector<std::wstring> names;
    std::unordered_set<std::wstring> used;
    auto addAnchor = [&](const char* utf8) {
        std::wstring s = DecodeUtf8(std::string(utf8));
        if (used.insert(s).second) names.push_back(std::move(s));
    };
    for (const char* s : kAnchorsSimp) { addAnchor(s); ++ds.stats.simpAnchors; }
    for (const char* s : kAnchorsTrad) { addAnchor(s); ++ds.stats.tradAnchors; }
    for (const char* s : kAnchorsPoly) { addAnchor(s); ++ds.stats.polyAnchors; }
    for (const char* s : kAnchorsMixed) { addAnchor(s); ++ds.stats.mixedAnchors; }
    for (const char* s : kAnchorsSingle) { addAnchor(s); ++ds.stats.singleAnchors; }
    const size_t anchorCount = names.size();

    // 2) 按固定公式生成其余名称，直到正好 1,000 个。
    const std::vector<std::wstring> simp = DecodeCharPool(kPoolSimpUtf8);
    const std::vector<std::wstring> trad = DecodeCharPool(kPoolTradUtf8);
    const std::vector<std::wstring> poly = DecodeCharPool(kPoolPolyUtf8);
    if (simp.empty() || trad.empty() || poly.empty()) return ds;

    int gen = 0;
    while (names.size() < kBenchAppCount) {
        const int len = 1 + (gen % 8);  // 长度 1–8 个汉字，全部长度都有覆盖
        const int pick = gen % 6;
        const std::vector<std::wstring>* pool = &simp;
        int* counter = &ds.stats.generatedSimp;
        if (pick == 3) {
            pool = &trad;
            counter = &ds.stats.generatedTrad;
        } else if (pick == 4) {
            pool = &poly;
            counter = &ds.stats.generatedPoly;
        }
        std::wstring s;
        s.reserve(8);
        for (int k = 0; k < len; ++k) {
            s += PickFromPool(*pool, static_cast<size_t>(gen) * 8u + static_cast<size_t>(k), 1u);
        }
        size_t salt = 2;
        while (used.find(s) != used.end()) {
            s.clear();
            for (int k = 0; k < len; ++k) {
                s += PickFromPool(*pool, static_cast<size_t>(gen) * 8u + static_cast<size_t>(k), salt);
            }
            ++salt;
        }
        used.insert(s);
        names.push_back(std::move(s));
        ++(*counter);
        ++gen;
    }

    // 3) 建索引：折叠名、合成身份、一次性预计算码点单元（此步耗时单独输出，不计入查询耗时）。
    std::unordered_set<std::wstring> polyChars;
    for (const auto& c : poly) polyChars.insert(c);
    ds.apps.reserve(names.size());
    for (size_t i = 0; i < names.size(); ++i) {
        BenchApp a;
        a.name = names[i];
        a.folded = FoldAsciiLower(a.name);
        a.id = L"bench://app/" + std::to_wstring(i);
        a.units = PinyinCore::BuildNameUnits(a.name);
        const int han = CountHan(a.name);
        if (han < ds.stats.hanMin) ds.stats.hanMin = han;
        if (han > ds.stats.hanMax) ds.stats.hanMax = han;
        if (HasNonHanVisible(a.name)) ++ds.stats.mixedNames;
        bool hasPoly = false;
        for (const wchar_t c : a.name) {
            if (polyChars.find(std::wstring(1, c)) != polyChars.end()) {
                hasPoly = true;
                break;
            }
        }
        if (hasPoly) ++ds.stats.polyCharNames;
        ds.apps.push_back(std::move(a));
    }

    // 4) 数据指纹（固定顺序、UTF-8 字节）。
    uint64_t nh = 1469598103934665603ULL;
    for (const auto& a : names) nh = Fnv1aUpdate(nh, EncodeUtf8(a) + "\n");
    ds.namesHash = nh;
    uint64_t qh = 1469598103934665603ULL;
    for (const BenchQuery& q : kBenchQueries) {
        ds.queries.push_back(q);
        ds.queryTexts.push_back(DecodeUtf8(std::string(q.utf8)));
        qh = Fnv1aUpdate(qh, std::string(q.id) + "\t" + q.category + "\t" + q.utf8 + "\n");
    }
    ds.queriesHash = qh;
    (void)anchorCount;
    return ds;
}

struct DirectScore {
    int app = -1;
    int score = 0;
};

struct PathOutcome {
    int rows = 0;
    int directHits = 0;
    int pinyinHits = 0;
    uint64_t checksum = 0;
};

uint64_t MixChecksum(uint64_t h, uint64_t v) {
    h ^= v;
    h *= 1099511628211ULL;
    return h;
}

// 关闭路径的原应用直接匹配阶段（与生产 RunSearch 的默认应用循环一致）：
// FoldString 对 ASCII/汉字等价于 FoldAsciiLower；合成应用的 exactOnly=false、无描述、无使用/置顶/学习加分。
int RunDirectPhase(const std::vector<BenchApp>& apps, const std::wstring& query,
                   std::vector<DirectScore>& out) {
    out.clear();
    const std::wstring foldedQuery = FoldAsciiLower(query);
    for (size_t i = 0; i < apps.size(); ++i) {
        const BenchApp& a = apps[i];
        const WoxMatch m = WoxFuzzyMatch(foldedQuery, a.folded);
        int total = m.score;
        if (total <= 0) continue;
        total *= 10;  // 生产：Wox 分乘 10，再叠加 AppBaseBonus（合成应用为 0）
        out.push_back({static_cast<int>(i), total});
    }
    std::sort(out.begin(), out.end(), [&apps](const DirectScore& x, const DirectScore& y) {
        if (x.score != y.score) return x.score > y.score;
        return apps[static_cast<size_t>(x.app)].folded < apps[static_cast<size_t>(y.app)].folded;
    });
    return static_cast<int>(out.size());
}

uint64_t DirectRowsChecksum(const std::vector<DirectScore>& rows, size_t kept) {
    uint64_t h = 1469598103934665603ULL;
    h = MixChecksum(h, kept);
    for (size_t i = 0; i < kept; ++i) {
        h = MixChecksum(h, static_cast<uint64_t>(static_cast<uint32_t>(rows[i].app)));
        h = MixChecksum(h, static_cast<uint64_t>(static_cast<uint32_t>(rows[i].score)));
    }
    return h;
}

// 关闭路径：原直接匹配 + 排序 + 末尾按默认 maxRows 截断。
PathOutcome RunOffPath(const std::vector<BenchApp>& apps, const std::wstring& query,
                       std::vector<DirectScore>& directScratch) {
    PathOutcome out;
    out.directHits = RunDirectPhase(apps, query, directScratch);
    size_t kept = directScratch.size();
    if (kept > static_cast<size_t>(kBenchMaxRows)) kept = static_cast<size_t>(kBenchMaxRows);
    out.rows = static_cast<int>(kept);
    out.checksum = DirectRowsChecksum(directScratch, kept);
    return out;
}

// 开启路径：真实生产代码的原直接匹配 + 拼音匹配 + 合并（与 RunSearch 的拼音接入段同序）。
PathOutcome RunOnPath(const std::vector<BenchApp>& apps, const std::wstring& query,
                      std::vector<DirectScore>& directScratch) {
    PathOutcome out;
    out.directHits = RunDirectPhase(apps, query, directScratch);

    if (PinyinCore::IsValidQuery(query)) {
        std::vector<AppSearchMerge::DirectApp> direct;
        direct.reserve(directScratch.size());
        for (const auto& r : directScratch) {
            AppSearchMerge::DirectApp d;
            d.app = r.app;
            d.identity = apps[static_cast<size_t>(r.app)].id;
            direct.push_back(std::move(d));
        }
        std::vector<AppSearchMerge::PinyinCandidate> candidates;
        for (size_t i = 0; i < apps.size(); ++i) {
            const BenchApp& a = apps[i];
            if (!a.units.hasHan) continue;  // 与生产一致：无汉字直接跳过
            const PinyinCore::Match m = PinyinCore::MatchNameWithUnits(a.name, a.units, query);
            if (!m.matched) continue;
            ++out.pinyinHits;
            AppSearchMerge::PinyinCandidate c;
            c.app = static_cast<int>(i);
            c.identity = a.id;
            c.folded = a.folded;
            c.baseScore = 0;  // 与关闭路径同一合成数据余额：无使用/置顶/学习加分
            c.atStart = m.atStart;
            c.start = m.start;
            c.end = m.end;
            c.nameLength = a.name.size();
            candidates.push_back(std::move(c));
        }
        if (!candidates.empty()) {
            const std::vector<AppSearchMerge::MergedRow> rows =
                AppSearchMerge::MergeAppRows(direct, candidates, kBenchMaxRows);
            out.rows = static_cast<int>(rows.size());
            uint64_t h = 1469598103934665603ULL;
            h = MixChecksum(h, rows.size());
            for (const auto& row : rows) {
                h = MixChecksum(h, static_cast<uint64_t>(row.pinyin ? 1u : 0u));
                h = MixChecksum(h, static_cast<uint64_t>(static_cast<uint32_t>(row.app)));
                if (row.pinyin) {
                    h = MixChecksum(h, static_cast<uint64_t>(row.pinyinStart));
                    h = MixChecksum(h, static_cast<uint64_t>(row.pinyinEnd));
                } else {
                    h = MixChecksum(h, static_cast<uint64_t>(static_cast<uint32_t>(row.directIndex)));
                }
            }
            out.checksum = h;
            return out;
        }
    }

    size_t kept = directScratch.size();
    if (kept > static_cast<size_t>(kBenchMaxRows)) kept = static_cast<size_t>(kBenchMaxRows);
    out.rows = static_cast<int>(kept);
    out.checksum = DirectRowsChecksum(directScratch, kept);
    return out;
}

double Median(std::vector<double> values) {
    if (values.empty()) return 0.0;
    std::sort(values.begin(), values.end());
    const size_t n = values.size();
    if (n % 2 == 1) return values[n / 2];
    return (values[n / 2 - 1] + values[n / 2]) / 2.0;
}

struct BenchSummary {
    double offOverallMedian = 0.0;
    double onOverallMedian = 0.0;
    double medianDelta = 0.0;
    double maxPerQueryDelta = 0.0;
    int maxPerQueryDeltaIndex = -1;
    double maxSingleOn = 0.0;
    int maxSingleOnQuery = -1;
    int maxSingleOnRound = -1;
    double maxSingleOff = 0.0;
    bool pass = false;
};

int RunBenchmark(const char* outPath) {
    using Clock = std::chrono::steady_clock;

    // 建索引（含 NameUnits）在预热前一次完成并单独计时。
    const auto idxStart = Clock::now();
    BenchDataset ds = BuildBenchmarkDataset();
    const auto idxEnd = Clock::now();
    const double indexMs = std::chrono::duration<double, std::milli>(idxEnd - idxStart).count();

    if (ds.apps.size() != kBenchAppCount || ds.queries.empty()) {
        std::printf("ERROR: benchmark dataset malformed names=%zu queries=%zu\n", ds.apps.size(),
                    ds.queries.size());
        return 2;
    }

    std::printf("BENCHMARK stage=dataset names=%zu unique_expected=%zu queries=%zu\n",
                ds.apps.size(), kBenchAppCount, ds.queries.size());
    std::printf("BENCHMARK dataset_stats simp_anchors=%d trad_anchors=%d poly_anchors=%d "
                "mixed_anchors=%d single_anchors=%d generated_simp=%d generated_trad=%d "
                "generated_poly=%d mixed_names=%d poly_char_names=%d han_len_min=%d han_len_max=%d\n",
                ds.stats.simpAnchors, ds.stats.tradAnchors, ds.stats.polyAnchors,
                ds.stats.mixedAnchors, ds.stats.singleAnchors, ds.stats.generatedSimp,
                ds.stats.generatedTrad, ds.stats.generatedPoly, ds.stats.mixedNames,
                ds.stats.polyCharNames, ds.stats.hanMin, ds.stats.hanMax);
    std::printf("BENCHMARK dataset_hashes names_fnv1a64=%016llx queries_fnv1a64=%016llx\n",
                static_cast<unsigned long long>(ds.namesHash),
                static_cast<unsigned long long>(ds.queriesHash));
    std::printf("BENCHMARK index_build_ms=%.4f (not counted in query timing)\n", indexMs);

    std::vector<DirectScore> directScratch;
    directScratch.reserve(ds.apps.size());
    uint64_t sink = 1469598103934665603ULL;

    // 预热 2 轮：全部查询、两条路径各跑一遍，不计时。
    for (int w = 0; w < kBenchWarmupRounds; ++w) {
        for (size_t qi = 0; qi < ds.queries.size(); ++qi) {
            const PathOutcome off = RunOffPath(ds.apps, ds.queryTexts[qi], directScratch);
            sink = MixChecksum(sink, off.checksum);
            const PathOutcome on = RunOnPath(ds.apps, ds.queryTexts[qi], directScratch);
            sink = MixChecksum(sink, on.checksum);
        }
    }

    const size_t nq = ds.queries.size();
    std::vector<std::vector<double>> offMs(nq, std::vector<double>(kBenchMeasuredRounds, 0.0));
    std::vector<std::vector<double>> onMs(nq, std::vector<double>(kBenchMeasuredRounds, 0.0));
    std::vector<PathOutcome> lastOutcome(nq);

    for (int r = 0; r < kBenchMeasuredRounds; ++r) {
        for (size_t qi = 0; qi < nq; ++qi) {
            const auto o0 = Clock::now();
            const PathOutcome off = RunOffPath(ds.apps, ds.queryTexts[qi], directScratch);
            const auto o1 = Clock::now();
            const PathOutcome on = RunOnPath(ds.apps, ds.queryTexts[qi], directScratch);
            const auto o2 = Clock::now();
            offMs[qi][static_cast<size_t>(r)] =
                std::chrono::duration<double, std::milli>(o1 - o0).count();
            onMs[qi][static_cast<size_t>(r)] =
                std::chrono::duration<double, std::milli>(o2 - o1).count();
            sink = MixChecksum(sink, off.checksum);
            sink = MixChecksum(sink, on.checksum);
            if (r == kBenchMeasuredRounds - 1) lastOutcome[qi] = on;
        }
    }
    std::printf("BENCHMARK checksum=%016llx\n", static_cast<unsigned long long>(sink));

    // 逐查询 5 轮中位数与汇总。
    std::vector<double> offMedians(nq, 0.0);
    std::vector<double> onMedians(nq, 0.0);
    BenchSummary sum;
    for (size_t qi = 0; qi < nq; ++qi) {
        offMedians[qi] = Median(offMs[qi]);
        onMedians[qi] = Median(onMs[qi]);
        const double delta = onMedians[qi] - offMedians[qi];
        if (qi == 0 || delta > sum.maxPerQueryDelta) {
            sum.maxPerQueryDelta = delta;
            sum.maxPerQueryDeltaIndex = static_cast<int>(qi);
        }
        double singleOnMax = 0.0;
        int singleOnRound = 0;
        for (int r = 0; r < kBenchMeasuredRounds; ++r) {
            const double v = onMs[qi][static_cast<size_t>(r)];
            if (v > singleOnMax) {
                singleOnMax = v;
                singleOnRound = r;
            }
            const double voff = offMs[qi][static_cast<size_t>(r)];
            if (voff > sum.maxSingleOff) sum.maxSingleOff = voff;
        }
        if (sum.maxSingleOn == 0.0 || singleOnMax > sum.maxSingleOn) {
            sum.maxSingleOn = singleOnMax;
            sum.maxSingleOnQuery = static_cast<int>(qi);
            sum.maxSingleOnRound = singleOnRound;
        }
    }
    sum.offOverallMedian = Median(offMedians);
    sum.onOverallMedian = Median(onMedians);
    sum.medianDelta = sum.onOverallMedian - sum.offOverallMedian;
    sum.pass = (sum.medianDelta <= kThresholdMedianDeltaMs) &&
               (sum.maxPerQueryDelta <= kThresholdMaxQueryDeltaMs) &&
               (sum.maxSingleOn <= kThresholdMaxSingleOnMs);

    // 写原始逐查询数据 TSV（UTF-8 无 BOM）。
    std::ofstream tsv(outPath, std::ios::binary | std::ios::trunc);
    if (!tsv) {
        std::printf("ERROR: cannot write benchmark TSV: %s\n", outPath);
        return 2;
    }
    tsv << "query_id\tcategory\tquery\t";
    for (int r = 1; r <= kBenchMeasuredRounds; ++r) tsv << "off_r" << r << "_ms\t";
    for (int r = 1; r <= kBenchMeasuredRounds; ++r) tsv << "on_r" << r << "_ms\t";
    tsv << "off_median_ms\ton_median_ms\tdelta_median_ms\tdirect_hits\tpinyin_hits\n";
    char buf[64];
    for (size_t qi = 0; qi < nq; ++qi) {
        const BenchQuery& q = ds.queries[qi];
        tsv << q.id << '\t' << q.category << '\t' << q.utf8 << '\t';
        for (int r = 0; r < kBenchMeasuredRounds; ++r) {
            std::snprintf(buf, sizeof(buf), "%.4f\t", offMs[qi][static_cast<size_t>(r)]);
            tsv << buf;
        }
        for (int r = 0; r < kBenchMeasuredRounds; ++r) {
            std::snprintf(buf, sizeof(buf), "%.4f\t", onMs[qi][static_cast<size_t>(r)]);
            tsv << buf;
        }
        std::snprintf(buf, sizeof(buf), "%.4f\t%.4f\t%.4f\t%d\t%d\n", offMedians[qi], onMedians[qi],
                      onMedians[qi] - offMedians[qi], lastOutcome[qi].directHits,
                      lastOutcome[qi].pinyinHits);
        tsv << buf;
    }
    tsv.flush();
    const bool tsvOk = static_cast<bool>(tsv);
    tsv.close();
    if (!tsvOk) {
        std::printf("ERROR: failed flushing benchmark TSV: %s\n", outPath);
        return 2;
    }

    std::printf("BENCHMARK spec warmup_rounds=%d measured_rounds=%d queries=%zu names=%zu "
                "max_rows=%d timer=steady_clock\n",
                kBenchWarmupRounds, kBenchMeasuredRounds, nq, ds.apps.size(), kBenchMaxRows);
    std::printf("BENCHMARK off_overall_median_ms=%.4f on_overall_median_ms=%.4f "
                "median_delta_ms=%.4f\n",
                sum.offOverallMedian, sum.onOverallMedian, sum.medianDelta);
    std::printf("BENCHMARK max_per_query_median_delta_ms=%.4f query=%s\n", sum.maxPerQueryDelta,
                sum.maxPerQueryDeltaIndex >= 0
                    ? ds.queries[static_cast<size_t>(sum.maxPerQueryDeltaIndex)].id
                    : "-");
    std::printf("BENCHMARK max_single_on_ms=%.4f query=%s round=%d\n", sum.maxSingleOn,
                sum.maxSingleOnQuery >= 0 ? ds.queries[static_cast<size_t>(sum.maxSingleOnQuery)].id
                                          : "-",
                sum.maxSingleOnRound + 1);
    std::printf("BENCHMARK max_single_off_ms=%.4f\n", sum.maxSingleOff);
    std::printf("BENCHMARK thresholds median_delta<=%.1fms max_per_query_delta<=%.1fms "
                "max_single_on<=%.1fms\n",
                kThresholdMedianDeltaMs, kThresholdMaxQueryDeltaMs, kThresholdMaxSingleOnMs);
    std::printf("BENCHMARK_RESULT=%s\n", sum.pass ? "PASS" : "FAIL");
    std::printf("BENCHMARK_TSV=%s rows=%zu\n", outPath, nq + 1);
    return sum.pass ? 0 : 3;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc == 1) return RunSelfTests();
    if (argc == 3 && std::strcmp(argv[1], "--fixtures") == 0) return RunFixtures(argv[2]);
    if (argc == 3 && std::strcmp(argv[1], "--app-search") == 0) return RunAppSearchCases(argv[2]);
    if (argc == 3 && std::strcmp(argv[1], "--benchmark") == 0) return RunBenchmark(argv[2]);
    std::printf("usage: pinyin_core_tests [--fixtures <path-to-tsv>] [--app-search <path-to-tsv>] "
                "[--benchmark <out-tsv>]\n");
    return 2;
}
