// 本地语言入口、主搜索与操作/详情面板/F1 帮助页文案表独立测试程序（不依赖 Windows API，只使用标准 C++17）。
// 由 tests/run_l10n_tests.ps1 从 spotlight-launcher.wh.cpp 的 L10N CORE BEGIN/END 标记之间
// 抽取真实生产代码到 build/l10n_core_extracted.inc 后编译；不复制算法或词表，只校验生产表与语言规则。
// 输出全部为 ASCII：每个失败项输出 FAIL <name>，末尾输出 cases=N passed=N failed=N；有失败退出码 1。
#include <cstddef>
#include <cstdio>
#include <cwchar>
#include <string>

#include "l10n_core_extracted.inc"

namespace {

int g_cases = 0;
int g_passed = 0;
int g_failed = 0;

void Check(bool ok, const char* name) {
    ++g_cases;
    if (ok) {
        ++g_passed;
    } else {
        ++g_failed;
        std::printf("FAIL %s\n", name);
    }
}

bool HasCjk(const wchar_t* s) {
    if (!s) return false;
    for (const wchar_t* p = s; *p; ++p) {
        const wchar_t c = *p;
        if (c >= 0x4E00 && c <= 0x9FFF) return true;
    }
    return false;
}

bool IsValidKey(const wchar_t* key) {
    if (!key || !*key) return false;
    bool prevDot = true;  // 不允许以点开头
    bool hasDot = false;
    for (const wchar_t* p = key; *p; ++p) {
        const wchar_t c = *p;
        if (c == L'.') {
            if (prevDot) return false;
            prevDot = true;
            hasDot = true;
        } else if ((c >= L'a' && c <= L'z') || (c >= L'0' && c <= L'9') || c == L'_') {
            prevDot = false;
        } else {
            return false;
        }
    }
    return hasDot && !prevDot;
}

// 取出 en/zh 中的 %s、%d 等格式占位符序列（用分号连接），用于核对顺序与数量一致。
std::wstring FormatSpecs(const wchar_t* s) {
    std::wstring out;
    if (!s) return out;
    for (const wchar_t* p = s; *p; ++p) {
        if (*p == L'%' && (p[1] == L's' || p[1] == L'd')) {
            out += *p;
            out += p[1];
            out += L';';
            ++p;
        }
    }
    return out;
}

// 必须原样保留的技术记号（按键、产品名、命令/前缀），中文列不得漏掉或改写。
// 例外 1：模式胶囊的 Windows 指“打开的窗口”模式而非操作系统（术语表 8.2），按约定译成“窗口”。
// 例外 2：help.files.enter_or_leave 的英文 “Enter or leave...” 里 Enter 是句首动词“进入”（术语表 7.6），
//         不是按键名，中文“进入或退出文件浏览器”不含 Enter 不算漏译。
std::wstring ProtectedTokens(const wchar_t* s, const wchar_t* key) {
    static const wchar_t* const kTokens[] = {
        L"Ctrl+W", L"Ctrl+Shift+T", L"Windows", L"Everything", L"Enter", L"%s", L"%d",
    };
    const bool translateWindowsMode = key && wcscmp(key, L"main.activator.windows") == 0;
    const bool enterIsVerb = key && wcscmp(key, L"help.files.enter_or_leave") == 0;
    std::wstring found;
    if (!s) return found;
    // 按在原文中出现的先后顺序记录，避免只检查“出现过”而忽略顺序或次数。
    for (size_t pos = 0; s[pos];) {
        size_t bestPos = static_cast<size_t>(-1);
        int bestIdx = -1;
        for (int i = 0; i < static_cast<int>(sizeof(kTokens) / sizeof(kTokens[0])); ++i) {
            if (translateWindowsMode && i == 2) continue;
            if (enterIsVerb && i == 4) continue;
            const wchar_t* hit = wcsstr(s + pos, kTokens[i]);
            if (hit && static_cast<size_t>(hit - s) < bestPos) {
                bestPos = static_cast<size_t>(hit - s);
                bestIdx = i;
            }
        }
        if (bestIdx < 0) break;
        found += kTokens[bestIdx];
        found += L';';
        pos = bestPos + wcslen(kTokens[bestIdx]);
    }
    return found;
}

void ExpectEn(L10n::Text t, const wchar_t* expected, const char* name) {
    L10n::SetChinese(false);
    Check(wcscmp(L10n::Get(t), expected) == 0, name);
}

void TestLanguageDecision() {
    Check(L10n::DecideChinese(true, L"zh-CN"), "lang.zh_cn_is_chinese");
    Check(!L10n::DecideChinese(true, L"en"), "lang.en_is_english");
    Check(!L10n::DecideChinese(true, L"en-US"), "lang.en_us_is_english");
    Check(!L10n::DecideChinese(true, L"zh-TW"), "lang.zh_tw_is_english");
    Check(!L10n::DecideChinese(true, L"zh"), "lang.zh_is_english");
    Check(!L10n::DecideChinese(true, L"zh-cn"), "lang.zh_cn_lowercase_is_english");
    Check(!L10n::DecideChinese(true, L"ZH-CN"), "lang.zh_cn_uppercase_is_english");
    Check(!L10n::DecideChinese(true, L""), "lang.empty_is_english");
    Check(!L10n::DecideChinese(true, nullptr), "lang.null_is_english");
    Check(!L10n::DecideChinese(false, L"zh-CN"), "lang.read_failure_is_english");
    Check(!L10n::DecideChinese(false, nullptr), "lang.read_failure_null_is_english");
    Check(!L10n::IsZhCnTag(nullptr), "lang.null_tag_check");
}

void TestCacheAndGet() {
    L10n::SetChinese(true);
    Check(L10n::IsChinese(), "cache.chinese_on");
    Check(wcscmp(L10n::Get(L10n::Text::PlaceholderApps), L"搜索应用…") == 0,
          "get.zh_placeholder");
    Check(wcscmp(L10n::Get(L10n::Text::FooterOpen), L"打开") == 0, "get.zh_footer_open");
    Check(wcscmp(L10n::Get(L10n::Text::StateNoResults), L"没有结果") == 0,
          "get.zh_no_results");
    L10n::SetChinese(false);
    Check(!L10n::IsChinese(), "cache.english_off");
    Check(wcscmp(L10n::Get(L10n::Text::PlaceholderApps), L"Search applications…") == 0,
          "get.en_placeholder");
    Check(wcscmp(L10n::Get(L10n::Text::FooterOpen), L"Open") == 0, "get.en_footer_open");
    Check(wcscmp(L10n::Get(L10n::Text::StateNoResults), L"No results") == 0,
          "get.en_no_results");
}

void TestTableIntegrity() {
    Check(L10n::kEntryCount == static_cast<size_t>(L10n::Text::Count),
          "table.enum_count_matches");
    Check(L10n::kEntryCount > 0, "table.not_empty");

    for (size_t i = 0; i < L10n::kEntryCount; ++i) {
        const L10n::Entry& e = L10n::kEntries[i];
        const bool keyOk = IsValidKey(e.key);
        const bool enOk = e.en != nullptr && e.en[0] != L'\0';
        const bool zhOk = e.zhCN != nullptr && e.zhCN[0] != L'\0';
        const bool zhHasCjk = HasCjk(e.zhCN);
        const bool enNoCjk = enOk && !HasCjk(e.en);
        const bool specsOk = FormatSpecs(e.en) == FormatSpecs(e.zhCN);
        const bool tokensOk = ProtectedTokens(e.en, e.key) == ProtectedTokens(e.zhCN, e.key);
        bool uniqueKey = true;
        for (size_t j = 0; j < i; ++j) {
            if (wcscmp(L10n::kEntries[j].key, e.key) == 0) {
                uniqueKey = false;
                break;
            }
        }
        ++g_cases;
        if (keyOk && enOk && zhOk && zhHasCjk && enNoCjk && specsOk && tokensOk && uniqueKey) {
            ++g_passed;
        } else {
            ++g_failed;
            std::printf("FAIL table.entry[%zu] key_ok=%d en_ok=%d zh_ok=%d zh_cjk=%d en_no_cjk=%d "
                        "specs_ok=%d tokens_ok=%d unique=%d\n",
                        i, keyOk ? 1 : 0, enOk ? 1 : 0, zhOk ? 1 : 0, zhHasCjk ? 1 : 0,
                        enNoCjk ? 1 : 0, specsOk ? 1 : 0, tokensOk ? 1 : 0, uniqueKey ? 1 : 0);
        }
    }
}

void TestEnglishUnchanged() {
    // 英文列必须与改动前主搜索窗口的英文原文逐字一致（下面每行是改动前的原句）。
    ExpectEn(L10n::Text::PlaceholderApps, L"Search applications…", "en.placeholder_apps");
    ExpectEn(L10n::Text::SearchLabel, L"Search", "en.search_label");
    ExpectEn(L10n::Text::ActivatorWeb, L"Web", "en.activator_web");
    ExpectEn(L10n::Text::ActivatorCommands, L"Commands", "en.activator_commands");
    ExpectEn(L10n::Text::ActivatorBookmarks, L"Bookmarks", "en.activator_bookmarks");
    ExpectEn(L10n::Text::ActivatorClipboard, L"Clipboard", "en.activator_clipboard");
    ExpectEn(L10n::Text::ActivatorRecent, L"Recent files", "en.activator_recent");
    ExpectEn(L10n::Text::ActivatorAllFiles, L"All files", "en.activator_all_files");
    ExpectEn(L10n::Text::ActivatorWindows, L"Windows", "en.activator_windows");
    ExpectEn(L10n::Text::StateNoResults, L"No results", "en.no_results");
    ExpectEn(L10n::Text::StateIndexing, L"Indexing applications…", "en.indexing");
    ExpectEn(L10n::Text::StateSearching, L"Searching…", "en.searching");
    ExpectEn(L10n::Text::StateNoWindows, L"No open windows", "en.no_open_windows");
    ExpectEn(L10n::Text::StateTypeFolders, L"Type to search your folders…", "en.type_folders");
    ExpectEn(L10n::Text::SectionPinned, L"Pinned", "en.section_pinned");
    ExpectEn(L10n::Text::SectionRecent, L"Recent", "en.section_recent");
    ExpectEn(L10n::Text::SectionRecentFiles, L"Recent files", "en.section_recent_files");
    ExpectEn(L10n::Text::SectionSuggestions, L"Suggestions", "en.section_suggestions");
    ExpectEn(L10n::Text::TypeApplication, L"Application", "en.type_application");
    ExpectEn(L10n::Text::TypeRunCommand, L"Run command", "en.type_run_command");
    ExpectEn(L10n::Text::TypeStoreApp, L"Store app", "en.type_store_app");
    ExpectEn(L10n::Text::TypeWeb, L"Web", "en.type_web");
    ExpectEn(L10n::Text::TypeWebsite, L"Website", "en.type_website");
    ExpectEn(L10n::Text::TypeCommand, L"Command", "en.type_command");
    ExpectEn(L10n::Text::TypeFile, L"File", "en.type_file");
    ExpectEn(L10n::Text::TypeSetting, L"Setting", "en.type_setting");
    ExpectEn(L10n::Text::TypeCustomEntry, L"Custom entry", "en.type_custom_entry");
    ExpectEn(L10n::Text::TypeBookmark, L"Bookmark", "en.type_bookmark");
    ExpectEn(L10n::Text::TypeClipboard, L"Clipboard", "en.type_clipboard");
    ExpectEn(L10n::Text::TypeRecentFile, L"Recent file", "en.type_recent_file");
    ExpectEn(L10n::Text::TypeWindow, L"Window", "en.type_window");
    ExpectEn(L10n::Text::TypeFolder, L"Folder", "en.type_folder");
    ExpectEn(L10n::Text::TypeOnTop, L"On top", "en.type_on_top");
    ExpectEn(L10n::Text::TypeFileOrFolder, L"File or folder", "en.type_file_or_folder");
    ExpectEn(L10n::Text::ClipPinned, L"Clipboard (pinned)", "en.clip_pinned");
    ExpectEn(L10n::Text::ClipImageTitle, L"Image %d×%d", "en.clip_image_title");
    ExpectEn(L10n::Text::WebSearchTitle, L"Search the web for “%s”", "en.web_search_title");
    ExpectEn(L10n::Text::WebOpenTitle, L"Open “%s”", "en.web_open_title");
    ExpectEn(L10n::Text::FooterReindex, L"Reindex", "en.footer_reindex");
    ExpectEn(L10n::Text::FooterHelp, L"Help", "en.footer_help");
    ExpectEn(L10n::Text::FooterDetails, L"Details", "en.footer_details");
    ExpectEn(L10n::Text::FooterOpen, L"Open", "en.footer_open");
    ExpectEn(L10n::Text::FooterRun, L"Run", "en.footer_run");
    ExpectEn(L10n::Text::FooterBrowse, L"Browse", "en.footer_browse");
    ExpectEn(L10n::Text::FooterPreview, L"Preview", "en.footer_preview");
    ExpectEn(L10n::Text::FooterCopyAddress, L"Copy address", "en.footer_copy_address");
    ExpectEn(L10n::Text::FooterPaste, L"Paste", "en.footer_paste");
    ExpectEn(L10n::Text::FooterCopy, L"Copy", "en.footer_copy");
    ExpectEn(L10n::Text::FooterPin, L"Pin", "en.footer_pin");
    ExpectEn(L10n::Text::FooterUnpin, L"Unpin", "en.footer_unpin");
    ExpectEn(L10n::Text::FooterClose, L"Close", "en.footer_close");
    ExpectEn(L10n::Text::FooterMinimize, L"Minimize", "en.footer_minimize");
    ExpectEn(L10n::Text::FooterSwitch, L"Switch", "en.footer_switch");
    ExpectEn(L10n::Text::FooterOpenFolder, L"Open folder", "en.footer_open_folder");
    ExpectEn(L10n::Text::FooterShowInFolder, L"Show in folder", "en.footer_show_in_folder");
    ExpectEn(L10n::Text::NoticeCopied, L"Copied", "en.notice_copied");
    ExpectEn(L10n::Text::NoticeConfirm, L"Press Enter again to confirm", "en.notice_confirm");
    ExpectEn(L10n::Text::NoticeCtrlWClose, L"Ctrl+W again to close", "en.notice_ctrl_w_close");
    ExpectEn(L10n::Text::NoticeWindowsRefused, L"Windows refused that action",
             "en.notice_windows_refused");
    ExpectEn(L10n::Text::NoticeEverythingFallback, L"Everything not running · built-in scan",
             "en.notice_everything_fallback");
    ExpectEn(L10n::Text::NoticeNeedsAdmin, L"Needs administrator · can't control that window",
             "en.notice_needs_admin");
    ExpectEn(L10n::Text::NoticeNoOtherMonitor, L"No other monitor in that direction",
             "en.notice_no_other_monitor");
    ExpectEn(L10n::Text::NoticeAlwaysOnTopUndo, L"Always on top · Ctrl+Shift+T to undo",
             "en.notice_always_on_top_undo");
    ExpectEn(L10n::Text::NoticeNoLongerOnTop, L"No longer on top", "en.notice_no_longer_on_top");

    // ---- 任务 07D：操作/详情面板、窗口面板、F1 帮助页新增词条的英文原句（逐字来自改动前源码） ----
    ExpectEn(L10n::Text::PanelActions, L"Actions", "en.panel_actions");
    ExpectEn(L10n::Text::PanelInformation, L"Information", "en.panel_information");
    ExpectEn(L10n::Text::PanelDesktopApp, L"Desktop application", "en.panel_desktop_app");
    ExpectEn(L10n::Text::PanelStoreApp, L"Store application (MSIX)", "en.panel_store_app");
    ExpectEn(L10n::Text::PanelPinToTop, L"Pin to top", "en.panel_pin_to_top");
    ExpectEn(L10n::Text::PanelUnpinFromTop, L"Unpin from top", "en.panel_unpin_from_top");
    ExpectEn(L10n::Text::PanelRunAsAdmin, L"Run as administrator", "en.panel_run_as_admin");
    ExpectEn(L10n::Text::PanelOpenFileLocation, L"Open file location", "en.panel_open_file_location");
    ExpectEn(L10n::Text::PanelCopyPath, L"Copy path", "en.panel_copy_path");
    ExpectEn(L10n::Text::PanelProperties, L"Properties", "en.panel_properties");
    ExpectEn(L10n::Text::PanelRemoveFromRecents, L"Remove from recents", "en.panel_remove_from_recents");
    ExpectEn(L10n::Text::PanelWinClose, L"Close window", "en.panel_win_close");
    ExpectEn(L10n::Text::PanelWinMaxRestore, L"Maximize / restore", "en.panel_win_max_restore");
    ExpectEn(L10n::Text::PanelWinAlwaysOnTop, L"Always on top", "en.panel_win_always_on_top");
    ExpectEn(L10n::Text::PanelWinMoveNextMonitor, L"Move to next monitor", "en.panel_win_move_next_monitor");
    ExpectEn(L10n::Text::PanelWinMovePrevMonitor, L"Move to previous monitor", "en.panel_win_move_prev_monitor");
    ExpectEn(L10n::Text::InfoVersion, L"Version", "en.info_version");
    ExpectEn(L10n::Text::InfoCompany, L"Company", "en.info_company");
    ExpectEn(L10n::Text::InfoArchitecture, L"Architecture", "en.info_architecture");
    ExpectEn(L10n::Text::InfoPath, L"Path", "en.info_path");
    ExpectEn(L10n::Text::InfoSize, L"Size", "en.info_size");
    ExpectEn(L10n::Text::InfoModified, L"Modified", "en.info_modified");
    ExpectEn(L10n::Text::InfoUses, L"Uses", "en.info_uses");
    ExpectEn(L10n::Text::InfoLastUsed, L"Last used", "en.info_last_used");
    ExpectEn(L10n::Text::InfoNever, L"Never", "en.info_never");
    ExpectEn(L10n::Text::InfoProcess, L"Process", "en.info_process");
    ExpectEn(L10n::Text::InfoState, L"State", "en.info_state");
    ExpectEn(L10n::Text::WinStateMinimized, L"Minimized", "en.win_state_minimized");
    ExpectEn(L10n::Text::WinStateMaximized, L"Maximized", "en.win_state_maximized");
    ExpectEn(L10n::Text::WinStateNormal, L"Normal", "en.win_state_normal");
    ExpectEn(L10n::Text::WinStateOnTopSuffix, L" · always on top", "en.win_state_on_top_suffix");
    ExpectEn(L10n::Text::HelpTabShortcuts, L"Shortcuts", "en.help_tab_shortcuts");
    ExpectEn(L10n::Text::HelpTabCalculator, L"Calculator", "en.help_tab_calculator");
    ExpectEn(L10n::Text::HelpSecGettingAround, L"GETTING AROUND", "en.help_sec_getting_around");
    ExpectEn(L10n::Text::HelpSecActions, L"ACTIONS", "en.help_sec_actions");
    ExpectEn(L10n::Text::HelpSecPrefixes, L"PREFIXES", "en.help_sec_prefixes");
    ExpectEn(L10n::Text::HelpSecWindows, L"WINDOWS (win:)", "en.help_sec_windows");
    ExpectEn(L10n::Text::HelpSecClipboard, L"CLIPBOARD", "en.help_sec_clipboard");
    ExpectEn(L10n::Text::HelpSecCalculator, L"CALCULATOR", "en.help_sec_calculator");
    ExpectEn(L10n::Text::HelpSecFiles, L"FILES", "en.help_sec_files");
    ExpectEn(L10n::Text::HelpSecFilters, L"FILTERS", "en.help_sec_filters");
    ExpectEn(L10n::Text::HelpSecOperators, L"OPERATORS", "en.help_sec_operators");
    ExpectEn(L10n::Text::HelpSecConstants, L"CONSTANTS", "en.help_sec_constants");
    ExpectEn(L10n::Text::HelpSecFunctions, L"FUNCTIONS", "en.help_sec_functions");
    ExpectEn(L10n::Text::HelpSecNumbersUnits, L"NUMBERS & UNITS", "en.help_sec_numbers_units");
    ExpectEn(L10n::Text::HelpSecExample, L"EXAMPLE", "en.help_sec_example");
    ExpectEn(L10n::Text::HelpNavOpenClose, L"Open or close the bar", "en.help_nav_open_close");
    ExpectEn(L10n::Text::HelpNavMoveResults, L"Move through the results", "en.help_nav_move_results");
    ExpectEn(L10n::Text::HelpNavOpenSelected, L"Open the selected item", "en.help_nav_open_selected");
    ExpectEn(L10n::Text::HelpNavCloseDetails, L"Close the details panel, then the bar", "en.help_nav_close_details");
    ExpectEn(L10n::Text::HelpActActionsDetails, L"Actions and details (configurable)", "en.help_act_actions_details");
    ExpectEn(L10n::Text::HelpActPinUnpinApp, L"Pin or unpin the selected app", "en.help_act_pin_unpin_app");
    ExpectEn(L10n::Text::HelpActRebuildIndex, L"Rebuild the app index", "en.help_act_rebuild_index");
    ExpectEn(L10n::Text::HelpPrefixWebSearch, L"Web search (any engine)", "en.help_prefix_web_search");
    ExpectEn(L10n::Text::HelpPrefixBookmarksClip, L"Bookmarks / clipboard", "en.help_prefix_bookmarks_clip");
    ExpectEn(L10n::Text::HelpPrefixRecentFiles, L"Recent files / every folder", "en.help_prefix_recent_files");
    ExpectEn(L10n::Text::HelpPrefixOpenWindows, L"Open windows / commands", "en.help_prefix_open_windows");
    ExpectEn(L10n::Text::HelpPrefixModeName, L"Type a mode name to enter it", "en.help_prefix_mode_name");
    ExpectEn(L10n::Text::HelpClipPasteCopy, L"Paste it / just copy it", "en.help_clip_paste_copy");
    ExpectEn(L10n::Text::HelpClipPinUnpin, L"Pin or unpin an entry", "en.help_clip_pin_unpin");
    ExpectEn(L10n::Text::HelpClipRemove, L"Remove an entry", "en.help_clip_remove");
    ExpectEn(L10n::Text::HelpWinClose, L"Close it (press it twice)", "en.help_win_close");
    ExpectEn(L10n::Text::HelpWinMinimize, L"Minimize", "en.help_win_minimize");
    ExpectEn(L10n::Text::HelpWinMaxRestore, L"Maximize or restore", "en.help_win_max_restore");
    ExpectEn(L10n::Text::HelpWinKeepOnTop, L"Keep it always on top", "en.help_win_keep_on_top");
    ExpectEn(L10n::Text::HelpWinMoveMonitors, L"Move between monitors", "en.help_win_move_monitors");
    ExpectEn(L10n::Text::HelpWinProgramFolder, L"Open its program folder", "en.help_win_program_folder");
    ExpectEn(L10n::Text::HelpWinCopyProgramPath, L"Copy the program path", "en.help_win_copy_program_path");
    ExpectEn(L10n::Text::HelpCalcAsYouType, L"Calculations as you type", "en.help_calc_as_you_type");
    ExpectEn(L10n::Text::HelpCalcCopyResult, L"Copy the result", "en.help_calc_copy_result");
    ExpectEn(L10n::Text::HelpFileEnterLeave, L"Enter or leave the file browser", "en.help_file_enter_leave");
    ExpectEn(L10n::Text::HelpFileOpen, L"Open the file or folder", "en.help_file_open");
    ExpectEn(L10n::Text::HelpFileGoUp, L"Go up one folder", "en.help_file_go_up");
    ExpectEn(L10n::Text::HelpFileBackForward, L"Back and forward", "en.help_file_back_forward");
    ExpectEn(L10n::Text::HelpFileJumpLocation, L"Jump to a location or drive", "en.help_file_jump_location");
    ExpectEn(L10n::Text::HelpFileSwitchDrive, L"Switch drive (C:, D:, …)", "en.help_file_switch_drive");
    ExpectEn(L10n::Text::HelpFileEditPath, L"Edit the path", "en.help_file_edit_path");
    ExpectEn(L10n::Text::HelpFilePreview, L"Preview the file", "en.help_file_preview");
    ExpectEn(L10n::Text::HelpFileShowInFolder, L"Show it in its folder", "en.help_file_show_in_folder");
    ExpectEn(L10n::Text::HelpFileSort, L"Sort the list", "en.help_file_sort");
    ExpectEn(L10n::Text::HelpFileRename, L"Rename", "en.help_file_rename");
    ExpectEn(L10n::Text::HelpFileNewFolder, L"New folder", "en.help_file_new_folder");
    ExpectEn(L10n::Text::HelpFileTerminal, L"Terminal in this folder", "en.help_file_terminal");
    ExpectEn(L10n::Text::HelpFileCopyPath, L"Copy the path", "en.help_file_copy_path");
    ExpectEn(L10n::Text::HelpFilterExtension, L"Match by extension", "en.help_filter_extension");
    ExpectEn(L10n::Text::HelpFilterImagesDocsAudio, L"Images, documents, audio…", "en.help_filter_type");
    ExpectEn(L10n::Text::HelpFilterFoldersFiles, L"Only folders / only files", "en.help_filter_dir_or_file");
    ExpectEn(L10n::Text::HelpFilterSize, L"By size (<, >, 1mb..10mb)", "en.help_filter_size");
    ExpectEn(L10n::Text::HelpFilterModified, L"By date (week, 2026-01-31)", "en.help_filter_modified");
    ExpectEn(L10n::Text::HelpCalcOpBasic, L"Add, subtract, multiply, divide", "en.help_calc_op_basic");
    ExpectEn(L10n::Text::HelpCalcOpPower, L"Power: 2^10 = 1024", "en.help_calc_op_power");
    ExpectEn(L10n::Text::HelpCalcOpPercent, L"Percent: 15% = 0.15", "en.help_calc_op_percent");
    ExpectEn(L10n::Text::HelpCalcOpPercentAdd, L"Add or subtract a percentage", "en.help_calc_op_percent_add");
    ExpectEn(L10n::Text::HelpCalcOpFactorial, L"Factorial: 5! = 120", "en.help_calc_op_factorial");
    ExpectEn(L10n::Text::HelpCalcOpMod, L"Remainder: 10 mod 3 = 1", "en.help_calc_op_mod");
    ExpectEn(L10n::Text::HelpCalcOpOf, L"Multiply: 20% of 150 = 30", "en.help_calc_op_of");
    ExpectEn(L10n::Text::HelpCalcOpGroup, L"Group: (2+3)*4 = 20", "en.help_calc_op_group");
    ExpectEn(L10n::Text::HelpCalcConstGolden, L"Golden ratio: 1.61803", "en.help_calc_const_golden");
    ExpectEn(L10n::Text::HelpCalcConstAns, L"Last result", "en.help_calc_const_ans");
    ExpectEn(L10n::Text::HelpCalcFnRoots, L"Square and cube root", "en.help_calc_fn_roots");
    ExpectEn(L10n::Text::HelpCalcFnAbsSign, L"Absolute value, -1 / 0 / 1", "en.help_calc_fn_abs_sign");
    ExpectEn(L10n::Text::HelpCalcFnRounding, L"Rounding", "en.help_calc_fn_rounding");
    ExpectEn(L10n::Text::HelpCalcFnTrig, L"Trigonometry (radians)", "en.help_calc_fn_trig");
    ExpectEn(L10n::Text::HelpCalcFnInverseTrig, L"Inverse trigonometry", "en.help_calc_fn_inverse_trig");
    ExpectEn(L10n::Text::HelpCalcFnHyperbolic, L"Hyperbolic functions", "en.help_calc_fn_hyperbolic");
    ExpectEn(L10n::Text::HelpCalcFnLogs, L"Logs and e raised to x", "en.help_calc_fn_logs");
    ExpectEn(L10n::Text::HelpCalcUnitConvert, L"Convert compatible units", "en.help_calc_unit_convert");
    ExpectEn(L10n::Text::HelpCalcUnitTemperature, L"Temperature", "en.help_calc_unit_temperature");
    ExpectEn(L10n::Text::HelpCalcUnitOutputBases, L"Output hex, bin or oct", "en.help_calc_unit_output_bases");
    ExpectEn(L10n::Text::HelpCalcUnitInputBases, L"Hex, binary and octal input", "en.help_calc_unit_input_bases");
    ExpectEn(L10n::Text::HelpFooterScroll, L"Scroll", "en.help_footer_scroll");
    ExpectEn(L10n::Text::HelpPlaceholderShortcuts, L"Keyboard shortcuts and tips", "en.help_placeholder_shortcuts");
    ExpectEn(L10n::Text::HelpPlaceholderCalculator, L"Calculator syntax and examples", "en.help_placeholder_calculator");
    ExpectEn(L10n::Text::HelpFileBrowserOff, L"File browser is off in the mod's settings.", "en.help_files_disabled");
}

// 任务 07D：中文模式下操作/详情面板与 F1 帮助页的译文核对（逐字按术语表 7.5/7.6 与 07B 人工验收清单）。
void TestPanelAndHelpChinese() {
    L10n::SetChinese(true);
    Check(wcscmp(L10n::Get(L10n::Text::PanelActions), L"操作") == 0, "zh.panel_actions");
    Check(wcscmp(L10n::Get(L10n::Text::PanelInformation), L"信息") == 0, "zh.panel_information");
    Check(wcscmp(L10n::Get(L10n::Text::PanelDesktopApp), L"桌面应用") == 0, "zh.panel_desktop_app");
    Check(wcscmp(L10n::Get(L10n::Text::PanelStoreApp), L"商店应用 (MSIX)") == 0, "zh.panel_store_app");
    Check(wcscmp(L10n::Get(L10n::Text::PanelPinToTop), L"固定到顶部") == 0, "zh.panel_pin_to_top");
    Check(wcscmp(L10n::Get(L10n::Text::PanelRemoveFromRecents), L"从最近使用中移除") == 0,
          "zh.panel_remove_from_recents");
    Check(wcscmp(L10n::Get(L10n::Text::PanelWinMaxRestore), L"最大化 / 还原") == 0,
          "zh.panel_win_max_restore");
    Check(wcscmp(L10n::Get(L10n::Text::InfoModified), L"修改时间") == 0, "zh.info_modified");
    Check(wcscmp(L10n::Get(L10n::Text::InfoLastUsed), L"最近使用") == 0, "zh.info_last_used");
    Check(wcscmp(L10n::Get(L10n::Text::InfoNever), L"从未") == 0, "zh.info_never");
    Check(wcscmp(L10n::Get(L10n::Text::WinStateMinimized), L"已最小化") == 0, "zh.win_state_minimized");
    Check(wcscmp(L10n::Get(L10n::Text::WinStateMaximized), L"已最大化") == 0, "zh.win_state_maximized");
    Check(wcscmp(L10n::Get(L10n::Text::WinStateNormal), L"正常") == 0, "zh.win_state_normal");
    Check(wcscmp(L10n::Get(L10n::Text::WinStateOnTopSuffix), L" · 已置顶") == 0, "zh.win_state_on_top_suffix");
    Check(wcscmp(L10n::Get(L10n::Text::HelpTabShortcuts), L"快捷键") == 0, "zh.help_tab_shortcuts");
    Check(wcscmp(L10n::Get(L10n::Text::HelpTabCalculator), L"计算器") == 0, "zh.help_tab_calculator");
    Check(wcscmp(L10n::Get(L10n::Text::HelpSecGettingAround), L"基本操作") == 0, "zh.help_sec_getting_around");
    Check(wcscmp(L10n::Get(L10n::Text::HelpSecWindows), L"窗口（win:）") == 0, "zh.help_sec_windows");
    Check(wcscmp(L10n::Get(L10n::Text::HelpSecNumbersUnits), L"数字与单位") == 0, "zh.help_sec_numbers_units");
    Check(wcscmp(L10n::Get(L10n::Text::HelpSecFilters), L"筛选") == 0, "zh.help_sec_filters");
    Check(wcscmp(L10n::Get(L10n::Text::HelpNavCloseDetails), L"先关闭详情面板，再关闭搜索栏") == 0,
          "zh.help_nav_close_details");
    Check(wcscmp(L10n::Get(L10n::Text::HelpFileEnterLeave), L"进入或退出文件浏览器") == 0,
          "zh.help_file_enter_leave");
    Check(wcscmp(L10n::Get(L10n::Text::HelpFileSwitchDrive), L"切换驱动器（C:、D:、…）") == 0,
          "zh.help_file_switch_drive");
    Check(wcscmp(L10n::Get(L10n::Text::HelpCalcOpGroup), L"分组： (2+3)*4 = 20") == 0,
          "zh.help_calc_op_group");
    Check(wcscmp(L10n::Get(L10n::Text::HelpCalcOpOf), L"相乘：150 的 20% = 30") == 0,
          "zh.help_calc_op_of");
    Check(wcscmp(L10n::Get(L10n::Text::HelpFilterSize), L"按大小（<、>、1mb..10mb）") == 0,
          "zh.help_filter_size");
    Check(wcscmp(L10n::Get(L10n::Text::HelpFilterModified), L"按日期（week、2026-01-31）") == 0,
          "zh.help_filter_modified");
    Check(wcscmp(L10n::Get(L10n::Text::HelpPlaceholderShortcuts), L"键盘快捷键与使用提示") == 0,
          "zh.help_placeholder_shortcuts");
    Check(wcscmp(L10n::Get(L10n::Text::HelpPlaceholderCalculator), L"计算器语法与示例") == 0,
          "zh.help_placeholder_calculator");
    Check(wcscmp(L10n::Get(L10n::Text::HelpFileBrowserOff), L"文件浏览器已在 mod 设置中关闭。") == 0,
          "zh.help_files_disabled");
    L10n::SetChinese(false);
}

void TestFormat() {
    L10n::SetChinese(true);
    const std::wstring zh =
        L10n::Format(L10n::Get(L10n::Text::WebSearchTitle), L"100% weixin");
    Check(zh == L"在网页上搜索“100% weixin”", "format.zh_web_title_percent_literal");
    L10n::SetChinese(false);
    const std::wstring en = L10n::Format(L10n::Get(L10n::Text::WebOpenTitle), L"example.com");
    Check(en == L"Open “example.com”", "format.en_open_title");
}

}  // namespace

int main() {
    TestLanguageDecision();
    TestCacheAndGet();
    TestTableIntegrity();
    TestEnglishUnchanged();
    TestPanelAndHelpChinese();
    TestFormat();
    L10n::SetChinese(false);
    std::printf("cases=%d passed=%d failed=%d\n", g_cases, g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
