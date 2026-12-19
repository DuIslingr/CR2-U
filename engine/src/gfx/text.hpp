#pragma once
// The game's text as images (MVGL::Draw::TextRenderer; Android's Text2Bitmap): a line drawn white
// and antialiased in the release's font at a pixel size, into a bitmap the advance's width (plus
// twice the stroke) by the font's top-to-bottom extent, the baseline (size - 1) from its top. The
// fonts are the user's: Android's TypeBank Gothic Pro (assets/00000 Bold for Japanese, 00001
// Regular for English - Text2Bitmap's typefaces 0 and 1 - and the system's for the rest), the
// Vita's CR2/resources/font; the iPad's release uses iOS's own, so a system font stands in.
// FreeType (the system's) draws them; without it there is no text.

#include <memory>
#include <string>
#include <vector>

#include "assets/image.hpp"

namespace cr2 {

class TextRasterizer {
public:
    TextRasterizer();
    ~TextRasterizer();
    TextRasterizer(const TextRasterizer&) = delete;
    TextRasterizer& operator=(const TextRasterizer&) = delete;

    // a font file (OpenType / TrueType, face 0); false: none could be read
    bool load(const std::string& path, std::string* error = nullptr, int face = 0); // (`face`: a collection's)
    // the same from memory (the APK's fonts): `name` stands for its path
    bool loadMemory(std::vector<uint8_t> bytes, const std::string& name, std::string* error = nullptr);
    bool loaded() const;
    // a font for the code points the first lacks (as Android's Paint falls back on the system's:
    // Hangul, simplified Chinese), tried in the order added; false: none could be read
    bool addFallback(const std::string& path, std::string* error = nullptr, int face = 0);
    const std::string& path() const { return path_; }
    // whether this font or a fallback draws every code point of `utf8`; generation(): one more at each font
    // loaded or added (what drawsAll said may change)
    bool drawsAll(const std::string& utf8) const;
    int generation() const { return generation_; }

    // one line of UTF-8 at `sizePx` (rows top first): white, the coverage in alpha. Empty when the
    // text draws nothing. `width` / `height` the bitmap's (Text2Bitmap's measureText / font metrics)
    // `penX` (optional): each code point's left edge in the bitmap, and the end (size + 1).
    // `border` px (TextRenderer::SetBorderingEnable - getShadowBitmap): under it the line again
    // filled and stroked that wide, black, `border` to the right, the bitmap 2 x `border` wider;
    // the line's pixels grey by their coverage over it, as TextRenderer's luminance-alpha texture
    // `outline`: the stroke `border` px all round instead, under the line where it is - no shadow to one side -, the
    // bitmap `border` larger each way
    Image render(const std::string& utf8, int sizePx, int& width, int& height, std::vector<float>* penX = nullptr,
                 int border = 0, bool outline = false);

    // Apple's (iOS, macOS): the system font of this PostScript name ("ArialMT", "HiraKakuProN-W6",
    // "PingFangSC-Regular") - its file from CoreText, its face in a collection by that name. False
    // elsewhere, or when the system has no such font (iOS keeps none at fixed paths)
    static bool appleFont(const std::string& postScriptName, std::string& path, int& face);
    // whether the font file has every code point of `utf8`: 1 yes, 0 no, -1 not a font FreeType reads
    static int covers(const std::string& path, const std::string& utf8);

    // the first of the candidates that loads (empty ones skipped)
    static std::string firstFont(const std::vector<std::string>& candidates);
    // Android's fonts beyond the AOSP file names, under `root` ("" on a device), in the order to try (as CRO-U's
    // ad7f7b3, Latin first for this game's English): the system's own font lists' (fonts_customization.xml,
    // font_fallback.xml, fonts.xml, the old fallback_fonts.xml / system_fonts.xml) default sans-serif family, then
    // the Japanese, Chinese (Simplified, Traditional) and Korean ones - the 400 weight first, no italics nor a
    // serif stand-in -, then the font folders' files (/system, /product, /system_ext, /vendor fonts/): sans faces,
    // CJK-named ones, the rest - no emoji, symbols or italics
    static std::vector<std::string> androidFonts(const std::string& root);

private:
    bool fullWidthCyrillic(void* face) const; // (an FT_Face)
    struct Impl;
    std::unique_ptr<Impl> impl_;
    std::string path_;
    int generation_ = 0;
};

} // namespace cr2
