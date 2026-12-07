// Offline probe for MicroTeX parse support (no Qt / no graphics backend).
// Builds the core library with a dummy Font so we can check which formulas
// parse, without needing a GUI.
#include <iostream>
#include <string>
#include <vector>
#include <exception>

#include "latex.h"
#include "graphic/graphic.h"

namespace tex {
class DummyFont : public Font {
public:
    float getSize() const override { return 10.f; }
    sptr<Font> deriveFont(int) const override { return sptrOf<DummyFont>(); }
    bool operator==(const Font&) const override { return false; }
    bool operator!=(const Font&) const override { return true; }
};
class DummyTextLayout : public TextLayout {
public:
    void getBounds(Rect& r) override { r.x = r.y = r.w = r.h = 0.f; }
    void draw(Graphics2D&, float, float) override {}
};
Font* Font::create(const std::string&, float) { return new DummyFont(); }
sptr<Font> Font::_create(const std::string&, int, float) { return sptrOf<DummyFont>(); }
sptr<TextLayout> TextLayout::create(const std::wstring&, const sptr<Font>&) {
    return sptrOf<DummyTextLayout>();
}
}  // namespace tex

int main() {
    tex::LaTeX::init("res");

    std::vector<std::pair<std::string, std::string>> cases = {
        {"inline mc2", "E = mc^2"},
        {"inline pyth", "a^2 + b^2 = c^2"},
        {"frac", "x = \\frac{-b \\pm \\sqrt{b^2 - 4ac}}{2a}"},
        {"integral", "\\int e^{i\\pi} + 1 = 0"},
        {"sum", "\\sum_{n=1}^{\\infty} \\frac{1}{n^2} = \\frac{\\pi^2}{6}"},
        {"trig", "\\sin^2\\theta + \\cos^2\\theta = 1"},
        {"quad", "\\qquad a^3 - b^3 = (a-b)(a^2+ab+b^2)"},
        {"nabla", "\\nabla \\cdot \\mathbf{E} = \\frac{\\rho}{\\varepsilon_0}"},
        {"pmatrix", "\\begin{pmatrix} 1 & 0 & 0\\\\ 0 & 1 & 0\\\\ 0 & 0 & 1 \\end{pmatrix}"},
        {"cases", "|x| = \\begin{cases} x, & x \\ge 0\\\\ -x, & x < 0 \\end{cases}"},
        {"aligned", "\\begin{aligned} (a+b)^2 &= a^2 + 2ab + b^2\\\\ (a-b)^2 &= a^2 - 2ab + b^2 \\end{aligned}"},
        {"operatorname", "\\det(A) = \\sum_{\\sigma\\in S_n} \\operatorname{sgn}(\\sigma)\\prod_{i=1}^{n} a_{i,\\sigma(i)}"},
        {"text", "f(x) = \\frac{1}{\\sqrt{2\\pi\\sigma^2}}\\exp\\!\\left(-\\frac{(x-\\mu)^2}{2\\sigma^2}\\right)"},
        {"mid", "P(A\\mid B) = \\frac{P(B\\mid A)P(A)}{P(B)}"},
        {"big", "\\frac{d}{dx}\\big[\\sin x\\big] = \\cos x"},
        {"psi", "i\\hbar\\frac{\\partial}{\\partial t}\\Psi = \\hat{H}\\Psi"},
        {"gamma", "E = \\gamma mc^2, \\quad \\gamma = \\frac{1}{\\sqrt{1-v^2/c^2}}"},
        {"mathbb", "\\mathbb{R}^n"},
        {"mathfrak", "\\mathfrak{g}"},
    };

    int ok = 0, fail = 0;
    for (const auto& c : cases) {
        try {
            std::wstring w(c.second.begin(), c.second.end());
            tex::TeXRender* r = tex::LaTeX::parse(w, 0, 20.f, 7.f, tex::black);
            if (r) {
                std::cout << "OK   " << c.first << "  " << r->getWidth() << "x" << r->getHeight() << "\n";
                delete r;
                ++ok;
            } else {
                std::cout << "NULL " << c.first << "\n";
                ++fail;
            }
        } catch (std::exception& e) {
            std::cout << "FAIL " << c.first << "  " << e.what() << "\n";
            ++fail;
        } catch (...) {
            std::cout << "FAIL " << c.first << "  (unknown exception)\n";
            ++fail;
        }
    }
    std::cout << "ok=" << ok << " fail=" << fail << "\n";
    return fail == 0 ? 0 : 1;
}
