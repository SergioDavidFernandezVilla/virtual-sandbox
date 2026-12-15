#include "sandbox/NeuralModel.hpp"
#include "sandbox/NeuralSamples.hpp"
#include <bit>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <numbers>
#include <algorithm>

using namespace vsb;
using V = glm::dvec3;
using Weights = std::array<double,2020>;
constexpr double h = 1./128;
void check(bool valid) {
    if (!valid) throw std::runtime_error("3D reference check failed");
}

Weights weights(const std::filesystem::path& path) {
    std::ifstream input(path,std::ios::binary|std::ios::ate);
    check(bool(input));
    ModelBytes bytes(size_t(input.tellg()));
    input.seekg(0).read(reinterpret_cast<char*>(bytes.data()),bytes.size());
    NeuralModel model{};
    auto gpu = decodeModel(bytes,model);
    check(model.supportsSdf3D() && encodeModel(gpu,model)==bytes);
    bytes.back() ^= std::byte{1};
    try { decodeModel(bytes,model); check(false); }
    catch (const std::runtime_error& error) {
        check(std::string(error.what()).find("VSBN")!=std::string::npos);
    }
    Weights w;
    for (size_t i=0;i<w.size();++i) {
        float f;
        std::memcpy(&f,gpu.data()+80+4*i,4);
        w[i]=f;
    }
    return w;
}

double predict(const Weights& w,V p) {
    double x[27]={p.x,p.y,p.z}, a[32];
    for(int k=0;k<4;++k) for(int j=0;j<3;++j) {
        const auto angle=p[j]*std::numbers::pi*(1<<k);
        x[3+6*k+2*j]=std::sin(angle);
        x[4+6*k+2*j]=std::cos(angle);
    }
    for(int j=0;j<32;++j) {
        double z=w[896+j];
        for(int i=0;i<27;++i) z+=x[i]*w[28*j+i];
        a[j]=z/(1+std::exp(-z));
    }
    double y=w[2016];
    for(int j=0;j<32;++j) {
        double z=w[1952+j];
        for(int i=0;i<32;++i) z+=a[i]*w[928+32*j+i];
        y+=w[1984+j]*z/(1+std::exp(-z));
    }
    return y;
}

double norm(const Weights& w,V p) {
    V g(0);
    for(V k : {V(1,-1,-1),V(-1,-1,1),V(-1,1,-1),V(1,1,1)})
        g+=k*predict(w,p+h*k)/(4*h);
    return std::sqrt(dot(g,g)+1e-8);
}

void reference(Weights w,double lambda) {
    const auto data=neuralSamples({});
    for(unsigned i : {0,14,26,857,896,927,928,1347,1951,1952,1978,1984,2015,2016}) {
        const double original=w[i];
        const auto loss=[&](double delta) {
            w[i]=original+delta;
            double sum=0;
            for(int j=0;j<256;++j) {
                double e=predict(w,V(data[j]))-data[j].w;
                double r=lambda ? norm(w,V(data[j+256]))-1 : 0;
                sum+=e*e+lambda*r*r;
            }
            return sum/256;
        };
        const auto derivative=[&](double d){return (loss(d)-loss(-d))/(2*d);};
        double g=derivative(1e-5), refined=derivative(5e-6);
        check(std::abs(g-refined)<1e-6);
        std::cout<<i<<" "<<refined<<"\n";
        w[i]=original;
    }
}

void samples(const std::filesystem::path& path) {
    for (const auto& file : {std::filesystem::path{},path}) {
        auto a=neuralSamples(file),b=neuralSamples(file);
        check(a.size()==257*512 && a.size()==b.size() && !std::memcmp(a.data(),b.data(),a.size()*sizeof(a[0])));
        int negative=0, positive=0;
        for(size_t i=0;i<a.size();++i) {
            if(i%512<64) check(a[i].w==0);
            if(i%512>=256) continue;
            const V p(a[i]);
            V d=abs(p)-.8;
            double exact=length(max(d,V(0)))+std::min(0.,std::max({d.x,d.y,d.z}));
            if(file.empty()) exact=std::abs(std::hypot(std::hypot(p.x,p.z)-.53,p.y)-.21)-.08;
            check(std::abs(exact-a[i].w)<1e-5);
            negative+=a[i].w<0;
            positive+=a[i].w>0;
        }
        check(negative && positive);
    }
    for(auto bad : {path.parent_path()/"missing.gltf",path.parent_path().parent_path()/"pbr_showcase"/"plane.gltf"}) {
        try {neuralSamples(bad);}
        catch(const std::exception&) {continue;}
        check(false);
    }
}

int main(int argc,char** argv) try {
    check(argc>=3);
    std::cout<<std::setprecision(15);
    std::string mode=argv[1];
    if(mode=="samples") samples(argv[2]);
    else if(mode=="audit") {
        const auto w=weights(argv[2]);
        const auto points=neuralSamples(argc>3 ? argv[3] : "",117);
        double mae=0,err=0;
        for(int i=0;i<64;++i) for(int j=0;j<64;++j) {
            mae+=std::abs(predict(w,V(points[i*512+j])));
            err+=std::abs(norm(w,V(points[i*512+j+256]))-1);
        }
        std::cout<<mae/4096<<" "<<err/4096<<"\n";
    } else reference(weights(argv[2]),std::stod(mode));
} catch(const std::exception& error) {
    std::cerr<<error.what();
    return 1;
}
