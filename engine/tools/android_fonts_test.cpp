// TextRasterizer::androidFonts on made-up Android systems (no device): the order the port tries a phone's fonts in
// when none of the usual files (Roboto-Regular.ttf, ...) is there - CR2-U #4. As CRO-U's ad7f7b3, Latin first.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "gfx/text.hpp"

namespace {
int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) ++failures, std::printf("FAIL: %s\n", what);
}

void put(const std::string& path, const std::string& text = "x") {
    std::filesystem::create_directories(std::filesystem::path(path).parent_path());
    std::ofstream(path, std::ios::binary) << text;
}

std::string rel(const std::string& root, const std::string& p) { return p.rfind(root, 0) == 0 ? p.substr(root.size()) : p; }

size_t at(const std::vector<std::string>& list, const std::string& root, const char* p) {
    for (size_t i = 0; i < list.size(); ++i)
        if (rel(root, list[i]) == p) return i;
    return size_t(-1);
}

void dump(const char* name, const std::string& root, const std::vector<std::string>& list) {
    std::printf("%s:", name);
    for (const std::string& p : list) std::printf(" %s", rel(root, p).c_str());
    std::printf("\n");
}
} // namespace

int main() {
    const std::string base = "android-fonts-test-root";
    std::filesystem::remove_all(base); // (an earlier run's - only its files, which this test made)
    using cr2::TextRasterizer;

    // AOSP Android 15: font_fallback.xml, variable Roboto (one file at every weight), the CJK collection for
    // Simplified Chinese with the serif collection as its serif stand-in
    {
        const std::string r = base + "/aosp15";
        put(r + "/system/etc/font_fallback.xml", R"(<?xml version="1.0" encoding="utf-8"?>
<familyset>
    <family name="sans-serif" supportedAxes="wght,ital">
        <font weight="100" style="normal">Roboto-Regular.ttf
            <axis tag="wdth" stylevalue="100" />
            <axis tag="wght" stylevalue="100" />
        </font>
        <font weight="400" style="normal">Roboto-Regular.ttf
            <axis tag="wght" stylevalue="400" />
        </font>
        <font weight="400" style="italic">Roboto-Regular.ttf
            <axis tag="ital" stylevalue="1" />
        </font>
    </family>
    <alias name="sans-serif-thin" to="sans-serif" weight="100" />
    <family lang="und-Arab" variant="elegant">
        <font weight="400" style="normal" postScriptName="NotoNaskhArabic">NotoNaskhArabic-Regular.ttf</font>
    </family>
    <family lang="zh-Hans">
        <font weight="400" style="normal" index="2" postScriptName="NotoSansCJKjp-Regular">
            NotoSansCJK-Regular.ttc
            <axis tag="wght" stylevalue="400" />
        </font>
        <font weight="400" style="normal" index="2" fallbackFor="serif"
              postScriptName="NotoSerifCJKjp-Regular">NotoSerifCJK-Regular.ttc
        </font>
    </family>
</familyset>
)");
        for (const char* f : {"Roboto-Regular.ttf", "NotoNaskhArabic-Regular.ttf", "NotoSansCJK-Regular.ttc", "NotoSerifCJK-Regular.ttc"})
            put(r + "/system/fonts/" + f);
        const auto list = TextRasterizer::androidFonts(r);
        dump("aosp15", r, list);
        check(!list.empty() && rel(r, list[0]) == "/system/fonts/Roboto-Regular.ttf", "AOSP 15: the sans-serif family first");
        check(at(list, r, "/system/fonts/NotoSansCJK-Regular.ttc") == 1, "AOSP 15: the CJK collection next");
        check(at(list, r, "/system/fonts/NotoSerifCJK-Regular.ttc") > 1 && at(list, r, "/system/fonts/NotoSerifCJK-Regular.ttc") < list.size(), "AOSP 15: the serif stand-in only from the folder scan");
        check(at(list, r, "/system/fonts/NotoNaskhArabic-Regular.ttf") > 1 && at(list, r, "/system/fonts/NotoNaskhArabic-Regular.ttf") < list.size(), "AOSP 15: Arabic only from the folder scan");
    }

    // A phone maker's system: its own families in fonts.xml, the Chinese one on the product partition; Korean
    // listed before Japanese (Japanese still before it), a listed file that isn't there
    {
        const std::string r = base + "/oem";
        put(r + "/system/etc/fonts.xml", R"(<familyset version="23">
<family name="sans-serif"><font weight="400" style="normal">MiSansVF.ttf</font></family>
<family lang="ko"><font weight="400" style="normal">OemKorean.ttf</font></family>
<family lang="zh-Hans zh-Hant"><font weight="400" style="normal">MiSansFallback.ttf</font></family>
<family lang="ja"><font weight="700" style="normal">OemGothic-Bold.ttf</font><font weight="400" style="normal">OemGothic.ttf</font></family>
<family lang="und-Thai"><font weight="400" style="normal">Missing.ttf</font></family>
</familyset>
)");
        for (const char* f : {"MiSansVF.ttf", "OemKorean.ttf", "OemGothic.ttf", "OemGothic-Bold.ttf"}) put(r + "/system/fonts/" + f);
        put(r + "/product/fonts/MiSansFallback.ttf");
        const auto list = TextRasterizer::androidFonts(r);
        dump("oem", r, list);
        check(!list.empty() && rel(r, list[0]) == "/system/fonts/MiSansVF.ttf", "OEM: the default family first");
        check(at(list, r, "/system/fonts/OemGothic.ttf") == 1, "OEM: Japanese's regular weight next");
        check(at(list, r, "/system/fonts/OemGothic-Bold.ttf") == 2, "OEM: Japanese's bold after it");
        check(at(list, r, "/product/fonts/MiSansFallback.ttf") == 3, "OEM: Chinese on the product partition, found");
        check(at(list, r, "/system/fonts/OemKorean.ttf") == 4, "OEM: Korean after Chinese");
    }

    // No font list at all: the folders' files, sans faces first, CJK-named next, no emoji or italics
    {
        const std::string r = base + "/bare";
        for (const char* f : {"HarmonyOS_Sans.ttf", "NotoColorEmoji.ttf", "SourceHanSansCN-Regular.otf", "Roboto-Italic.ttf",
                              "Clock.ttf", "readme.txt"})
            put(r + "/system/fonts/" + f);
        const auto list = TextRasterizer::androidFonts(r);
        dump("bare", r, list);
        check(!list.empty() && rel(r, list[0]) == "/system/fonts/HarmonyOS_Sans.ttf", "bare: a sans face first");
        check(at(list, r, "/system/fonts/SourceHanSansCN-Regular.otf") == 1, "bare: the CJK-named font next");
        check(at(list, r, "/system/fonts/Clock.ttf") == 2, "bare: the rest last");
        check(at(list, r, "/system/fonts/NotoColorEmoji.ttf") == size_t(-1), "bare: no emoji font");
        check(at(list, r, "/system/fonts/Roboto-Italic.ttf") == size_t(-1), "bare: no italics");
        check(at(list, r, "/system/fonts/readme.txt") == size_t(-1), "bare: fonts only");
    }

    check(TextRasterizer::androidFonts(base + "/none").empty(), "nothing there: nothing listed");
    std::filesystem::remove_all(base);
    std::printf(failures ? "%d failure(s)\n" : "android fonts: all passed\n", failures);
    return failures ? 1 : 0;
}
