#include "sandbox/NeuralSamples.hpp"
#include "sandbox/MeshLoader.hpp"
#include <algorithm>
#include <map>
#include <numbers>
#include <random>

namespace vsb {
namespace {
using V = glm::dvec3;
constexpr double pi = std::numbers::pi;
struct Triangle {
    V a,b,c;
    double cumulative;

    double distance(V p) const {
        const V n = glm::normalize(cross(b-a,c-a));
        double d = 10;
        bool inside = true;
        for (auto [u,v] : {std::pair{a,b}, {b,c}, {c,a}}) {
            const V e = v-u;
            inside &= dot(cross(e,p-u),n) >= 0;
            d = std::min(d,length(p-u-e*std::clamp(dot(p-u,e)/dot(e,e),0.,1.)));
        }
        return inside ? std::abs(dot(n,p-a)) : d;
    }

    double angle(V p) const {
        const V x = normalize(a-p), y = normalize(b-p), z = normalize(c-p);
        return 2*std::atan2(dot(x,cross(y,z)),1+dot(x,y)+dot(y,z)+dot(z,x));
    }
};

std::vector<Triangle> triangles(const std::filesystem::path& file) {
    const auto mesh = loadMesh(file);
    V lo(1e100), hi(-1e100);
    for (const auto& vertex : mesh.vertices) {
        V p(vertex.position);
        if (!std::isfinite(length(p))) throw std::runtime_error("Invalid mesh coordinates");
        lo = min(lo,p);
        hi = max(hi,p);
    }
    const auto extent = hi-lo;
    const double width = std::max({extent.x,extent.y,extent.z});
    if (std::min({extent.x,extent.y,extent.z}) <= 0) throw std::runtime_error("Flat SDF mesh");
    using Key = std::array<double,3>;
    std::map<std::pair<Key,Key>,unsigned> edges;
    std::vector<Triangle> result;
    double area = 0;
    for (size_t i=0; i<mesh.indices.size(); i+=3) {
        V p[3];
        Key key[3];
        for (int j=0; j<3; ++j) {
            p[j] = (V(mesh.vertices.at(mesh.indices.at(i+j)).position)-(lo+hi)*.5)*(1.6/width);
            key[j] = {p[j].x,p[j].y,p[j].z};
        }
        const double weight = length(cross(p[1]-p[0],p[2]-p[0]));
        if (!(weight>1e-14)) throw std::runtime_error("Degenerate SDF triangle");
        for (int j=0; j<3; ++j) ++edges[{key[j],key[(j+1)%3]}];
        area += weight;
        result.push_back({p[0],p[1],p[2],area});
    }
    for (const auto& [edge,count] : edges)
        if (count!=1 || !edges.contains({edge.second,edge.first}))
            throw std::runtime_error("Expected closed oriented SDF mesh");
    return result;
}
}

std::vector<glm::vec4> neuralSamples(const std::filesystem::path& mesh, unsigned seed) {
    const auto faces = mesh.empty() ? std::vector<Triangle>{} : triangles(mesh);
    std::mt19937 random(seed);
    const auto unit = [&] { return double(random()>>8)/16777216.; };
    const auto volume = [&] { return V{unit(),unit(),unit()}*2.-1.; };
    const auto surface = [&]() -> V {
        if (faces.empty()) {
            const double r = unit()<.5 ? .13 : .29;
            double v, rho;
            do {
                v = 2*pi*unit();
                rho = .53+r*std::cos(v);
            } while (unit()*(.53+r)>rho);
            const double u = 2*pi*unit();
            return {rho*std::cos(u),r*std::sin(v),rho*std::sin(u)};
        }
        const auto& t = *std::upper_bound(faces.begin(),faces.end(),unit()*faces.back().cumulative,
            [](double value,const Triangle& face){return value<face.cumulative;});
        const double u = std::sqrt(unit()), v = unit();
        return t.a*(1-u)+u*((1-v)*t.b+v*t.c);
    };
    const auto distance = [&](V p) {
        if (faces.empty()) {
            const double q = std::hypot(std::hypot(p.x,p.z)-.53,p.y);
            return std::max(q-.29,.13-q);
        }
        double angle = 0, d = 10;
        for (const auto& face : faces) {
            d = std::min(d,face.distance(p));
            if (d<1e-12) return 0.;
            angle += face.angle(p);
        }
        return std::abs(angle)>2*pi ? -d : d;
    };
    std::vector<glm::vec4> data;
    data.reserve(257*512);
    for (int batch=0; batch<257; ++batch) {
        for (int i=0; i<256; ++i) {
            V p = i<192 ? surface() : volume();
            if (i>=64 && i<192) p += volume()*.08;
            data.emplace_back(glm::vec3(p),i<64 ? 0.f : float(distance(p)));
        }
        for (int i=0; i<256; ++i) data.emplace_back(glm::vec3(volume()*(31./32)),0.f);
    }
    return data;
}
}
