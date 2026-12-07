// Records which (font, char code) pairs MicroTeX asks a graphics backend to
// draw, using a dummy backend. Lets us verify the vendored .ttf files really
// contain those code points, without a GUI.
#include <iostream>
#include <string>
#include <vector>

#include "latex.h"
#include "graphic/graphic.h"

using namespace tex;

struct DummyFont : Font {
    std::string label;
    explicit DummyFont(std::string l) : label(std::move(l)) {}
    float getSize() const override { return 10.f; }
    sptr<Font> deriveFont(int) const override { return sptrOf<DummyFont>(label); }
    bool operator==(const Font& o) const override {
        auto* p = dynamic_cast<const DummyFont*>(&o);
        return p && p->label == label;
    }
    bool operator!=(const Font& o) const override { return !(*this == o); }
};

Font* Font::create(const std::string& f, float) { return new DummyFont(f); }
sptr<Font> Font::_create(const std::string& n, int, float) {
    return sptrOf<DummyFont>(n);
}

class DummyTextLayout : public TextLayout {
public:
    void getBounds(Rect& r) override { r.x = r.y = r.w = r.h = 0.f; }
    void draw(Graphics2D&, float, float) override {}
};
sptr<TextLayout> TextLayout::create(const std::wstring&, const sptr<Font>&) {
    return sptrOf<DummyTextLayout>();
}

struct RecGraphics : Graphics2D {
    const Font* cur = nullptr;
    color col = black;
    Stroke stroke;
    float scx = 1.f, scy = 1.f;
    std::vector<std::pair<std::string, int>> chars;

    void setColor(color c) override { col = c; }
    color getColor() const override { return col; }
    void setStroke(const Stroke& s) override { stroke = s; }
    const Stroke& getStroke() const override { return stroke; }
    void setStrokeWidth(float) override {}
    const Font* getFont() const override { return cur; }
    void setFont(const Font* f) override { cur = f; }
    void translate(float, float) override {}
    void scale(float a, float b) override { scx *= a; scy *= b; }
    void rotate(float) override {}
    void rotate(float, float, float) override {}
    void reset() override { scx = scy = 1.f; }
    float sx() const override { return scx; }
    float sy() const override { return scy; }
    void drawChar(wchar_t c, float, float) override {
        auto* f = dynamic_cast<const DummyFont*>(cur);
        chars.emplace_back(f ? f->label : std::string("?"), int(c));
    }
    void drawText(const std::wstring&, float, float) override {}
    void drawLine(float, float, float, float) override {}
    void drawRect(float, float, float, float) override {}
    void fillRect(float, float, float, float) override {}
    void drawRoundRect(float, float, float, float, float, float) override {}
    void fillRoundRect(float, float, float, float, float, float) override {}
};

int main() {
    LaTeX::init("res");
    const std::string formula = "\\alpha + \\beta + \\sum_{n=1}^{\\infty} \\frac{1}{n^2} + \\sqrt{x} + \\pm";
    std::wstring w(formula.begin(), formula.end());
    TeXRender* r = LaTeX::parse(w, 0, 20.f, 7.f, black);
    RecGraphics g;
    r->draw(g, 0, 0);
    for (const auto& [label, chr] : g.chars) {
        std::cout << label << " U+" << std::hex << chr << std::dec << "\n";
    }
    delete r;
    return 0;
}
