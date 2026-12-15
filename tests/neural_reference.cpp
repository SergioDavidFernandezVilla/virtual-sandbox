// Independent binary64 objective. The seed is the exact bundled v2 FP32 payload.
#include <array>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <numbers>
#include <stdexcept>
#include <string>

namespace {
std::array<float,500> raw;
std::array<double,500> weights;

double predict(double x, double y) {
    std::array<double,16> a{x,y}, b{};
    int i=2;
    for (double freq : {std::numbers::pi, 2*std::numbers::pi})
        for (double v : {x,y}) {
            a[i++] = std::sin(freq*v);
            a[i++] = std::cos(freq*v);
        }
    for (int layer=0; layer<2; ++layer) {
        for (int j=0; j<16; ++j) {
            double t = weights[(layer ? 464 : 192)+j];
            for (int k=0; k<(layer ? 16 : 10); ++k)
                t += weights[(layer ? 208+16*j : 12*j)+k]*a[k];
            b[j] = t/(1+std::exp(-t));
        }
        a=b;
    }
    double output = weights[496];
    for (int j=0; j<16; ++j) output += weights[480+j]*a[j];
    return output;
}

struct Metrics { double data{}, eik{}, norm{}, err{}; };
Metrics evaluate(int width) {
    Metrics m;
    constexpr double h=1./128;
    for (int i=0; i<320; ++i) {
        const double angle=(i-256)*std::numbers::pi/32;
        const double x=i<256 ? (i%16+.5)/8-1 : .13+.56*std::cos(angle);
        const double y=i<256 ? (i/16+.5)/8-1 : -.09+.56*std::sin(angle);
        const double d=i<256 ? std::hypot(x-.13,y+.09)-.56 : 0;
        const double r=predict(x,y)-d;
        m.data += r*r/320;
    }
    const double scale=width==16 ? 1-h : 1;
    for (int i=0; i<width*width; ++i) {
        const double x=((i%width+.5)*2/width-1)*scale;
        const double y=((i/width+.5)*2/width-1)*scale;
        const double dx=(predict(x+h,y)-predict(x-h,y))/(2*h);
        const double dy=(predict(x,y+h)-predict(x,y-h))/(2*h);
        const double n=std::sqrt(dx*dx+dy*dy+1e-8);
        const double area=1./(width*width);
        m.eik += (n-1)*(n-1)*area;
        m.norm += n*area;
        m.err += std::abs(n-1)*area;
    }
    return m;
}
}

int main(int argc, char** argv) {
    if (argc!=3) return 1;
    std::ifstream file(std::filesystem::path(argv[1]),std::ios::binary);
    if (!file.seekg(128).read(reinterpret_cast<char*>(raw.data()),sizeof raw) || file.peek()!=EOF) return 2;
    std::copy(raw.begin(),raw.end(),weights.begin());
    std::cout.precision(12);
    if (std::string(argv[2])=="dense") {
        const auto m=evaluate(128);
        std::cout << m.data << ' ' << m.eik << ' ' << m.norm << ' ' << m.err << '\n';
        return 0;
    }
    const double lambda=std::stod(argv[2]);
    for (int i : {0,1,4,9,12,67,189,192,207,208,223,319,451,463,464,479,480,487,495,496}) {
        const double original=weights[i];
        const auto loss=[&](double step) {
            weights[i]=original+step;
            const auto m=evaluate(16);
            return m.data+lambda*m.eik;
        };
        const double delta=.001*std::max(1.,std::abs(original));
        const double g=(loss(delta)-loss(-delta))/(2*delta);
        const double refined=(loss(delta/2)-loss(-delta/2))/delta;
        if (!std::isfinite(g) || std::abs(g-refined)>1e-5) return 3;
        weights[i]=original;
        std::cout << i << ' ' << refined << '\n';
    }
}
