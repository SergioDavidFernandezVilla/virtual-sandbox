#include "sandbox/NeuralModel.hpp"
#include <bit>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace vsb {
bool NeuralModel::supportsSdf3D() const {
    return lower == std::array{-1.f,-1.f,-1.f} && upper == std::array{1.f,1.f,1.f} && inputs == 3 && bands == 4 &&
        layers == std::vector<DenseLayer>{{27,32,2,0}, {32,32,2,3712}, {32,1,0,7936}};
}

bool NeuralModel::supportsSdfTraining() const {
    return lower == std::array{-1.f,-1.f,0.f} && upper == std::array{1.f,1.f,0.f} && inputs == 2 && bands == 2 &&
        layers == std::vector<DenseLayer>{{10,16,2,0}, {16,16,2,832}, {16,1,0,1920}};
}

static NeuralModel validateLegacy(std::span<const std::byte> bytes) {
    static_assert(std::endian::native == std::endian::little && sizeof(float) == 4);
    const auto word = [&](std::size_t i) {
        std::uint32_t value;
        std::memcpy(&value, bytes.data() + i * 4, 4);
        return value;
    };
    if (bytes.size() < 32 || word(0) != 0x4e425356 || word(1) != 1 || word(7))
        throw std::runtime_error("Invalid VSBN magic, version or reserved bits");
    const auto count = word(3);
    NeuralModel model{word(4), word(5), word(2), {}};
    if (!count || count > 8 || model.headerBytes != 32 + count * 16 ||
        bytes.size() != std::uint64_t(model.headerBytes) + word(6))
        throw std::runtime_error("Invalid VSBN header or payload size");
    if (!model.inputs || model.inputs > 128 || model.bands > 8)
        throw std::runtime_error("Invalid VSBN inputs or Fourier bands");
    auto width = model.inputs * (1 + 2 * model.bands);
    std::uint32_t offset = 0;
    for (unsigned i = 0; i < count; ++i) {
        const auto k = 8 + i * 4;
        DenseLayer layer{word(k), word(k+1), word(k+2), word(k+3)};
        if (width > 128 || layer.inputs != width || !layer.outputs || layer.outputs > 128 ||
            layer.activation > 3 || layer.offset != offset)
            throw std::runtime_error("Invalid VSBN layer shape, activation or offset");
        // Bounded dimensions keep every partial offset below 529 KiB.
        const auto row = [&](unsigned n) {
            const auto stride = (n + 3u) & ~3u;
            if (offset + stride * 4 > word(6))
                throw std::runtime_error("Truncated VSBN row");
            for (unsigned j = 0; j < stride; ++j) {
                const auto bits = word((model.headerBytes + offset) / 4 + j);
                if (!std::isfinite(std::bit_cast<float>(bits)))
                    throw std::runtime_error("VSBN contains NaN or Inf");
                if (j >= n && bits)
                    throw std::runtime_error("Nonzero VSBN std430 padding");
            }
            offset += stride * 4;
        };
        for (unsigned j = 0; j < layer.outputs; ++j) row(width);
        row(layer.outputs);
        width = layer.outputs;
        model.layers.push_back(layer);
    }
    if (offset != word(6)) throw std::runtime_error("Trailing VSBN data");
    return model;
}

namespace {
using U32 = std::uint32_t;
void require(bool valid) {
    if (!valid) throw std::runtime_error("Invalid VSBN v2 size, topology, domain, checksum or payload");
}
U32 word(std::span<const std::byte> bytes, size_t i) {
    U32 value;
    require(i < bytes.size()/4);
    std::memcpy(&value, bytes.data()+4*i, 4);
    return value;
}
void put(ModelBytes& out, size_t i, U32 value) {
    std::memcpy(out.data()+4*i, &value, 4);
}
U32 checksum(std::span<const std::byte> bytes) {
    U32 crc = ~0u;
    for (size_t i=0; i<bytes.size(); ++i) {
        if (i<96 || i>=100) crc ^= std::to_integer<unsigned>(bytes[i]);
        for (int j=0; j<8; ++j)
            crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0u);
    }
    return ~crc;
}
float fromHalf(unsigned bits) {
    const unsigned exp = (bits >> 10) & 31;
    require(exp != 31);
    const float mantissa = float((bits & 1023) + (exp ? 1024 : 0));
    return std::ldexp(bits & 32768 ? -mantissa : mantissa, exp ? int(exp)-25 : -24);
}
unsigned toHalf(float value) {
    const float x = std::abs(value);
    require(x < 65520.f);
    int exp;
    std::frexp(x, &exp);
    const unsigned e = x != 0 && exp > -14 ? unsigned(exp+14) : 0;
    const float scaled = std::ldexp(x, e ? 25-int(e) : 24);
    unsigned n = unsigned(scaled);
    const float fraction = scaled-float(n);
    if (fraction > .5f || (fraction == .5f && (n & 1))) ++n;
    return (std::signbit(value) ? 32768u : 0u) | ((e ? (e-1)*1024 : 0) + n);
}
void domain(const NeuralModel& m) {
    require(m.inputs == 2 || m.inputs == 3);
    require(m.dtype == 1 || m.dtype == 2);
    for (unsigned i=0; i<3; ++i) {
        const float a = m.lower[i], b = m.upper[i];
        require(std::isfinite(a) && std::isfinite(b));
        require(i<m.inputs ? a<b : !(std::bit_cast<U32>(a) | std::bit_cast<U32>(b)));
    }
}
}

// GPU buffers retain the v1 FP32 descriptors, including for FP16 files.
ModelBytes decodeModel(std::span<const std::byte> file, NeuralModel& m) {
    if (word(file,1)==1) {
        m = validateLegacy(file);
        return {file.begin(),file.end()};
    }
    const auto w = [&](unsigned i) { return word(file,i); };
    require(file.size()>=128 && file.size()<=128+8*129*128*4 &&
            w(0)==0x4e425356 && w(1)==2 && w(2)==128 && w(23)==file.size()-128);
    require(w(24)==checksum(file));
    const unsigned count = w(7);
    require(count && count<=8 && w(4)<=8 && w(5)<=3 && (count>1 || !w(5)));
    for (unsigned i=25; i<32; ++i) require(!w(i));
    for (unsigned i=9+count; i<17; ++i) require(!w(i));
    m = NeuralModel{w(3),w(4),32+16*count,{}};
    m.dtype = w(6);
    for (unsigned i=0; i<3; ++i) {
        m.lower[i] = std::bit_cast<float>(w(17+i));
        m.upper[i] = std::bit_cast<float>(w(20+i));
    }
    domain(m);
    require(w(8)==m.inputs*(1+2*m.bands));
    ModelBytes gpu(m.headerBytes);
    put(gpu,0,w(0)); put(gpu,1,1); put(gpu,2,m.headerBytes); put(gpu,3,count);
    put(gpu,4,m.inputs); put(gpu,5,m.bands);
    size_t cursor = 128;
    const unsigned size = m.dtype==1 ? 4 : 2;
    const auto row = [&](unsigned width) {
        const unsigned stride = (width*size+15u)&~15u;
        require(cursor+stride<=file.size());
        const size_t start = gpu.size();
        gpu.resize(start+((width+3u)&~3u)*4);
        for (unsigned j=0; j<width; ++j) {
            U32 bits = 0;
            std::memcpy(&bits,file.data()+cursor+j*size,size);
            put(gpu,start/4+j,size==4 ? bits : std::bit_cast<U32>(fromHalf(bits)));
        }
        for (unsigned j=width*size; j<stride; ++j) require(file[cursor+j]==std::byte{});
        cursor += stride;
    };
    for (unsigned l=0; l<count; ++l) {
        const unsigned a=w(8+l), b=w(9+l), k=8+4*l;
        require(a && b && a<=128 && b<=128);
        const unsigned activation = l+1==count ? 0 : w(5);
        const unsigned offset = unsigned(gpu.size()-m.headerBytes);
        put(gpu,k,a); put(gpu,k+1,b); put(gpu,k+2,activation); put(gpu,k+3,offset);
        for (unsigned j=0; j<b; ++j) row(a);
        row(b);
    }
    require(cursor==file.size());
    put(gpu,6,unsigned(gpu.size()-m.headerBytes));
    m.layers = validateLegacy(gpu).layers;
    return gpu;
}

NeuralModel validateModel(std::span<const std::byte> file) {
    NeuralModel model{};
    decodeModel(file,model);
    return model;
}

ModelBytes encodeModel(std::span<const std::byte> gpu, const NeuralModel& m) {
    const auto actual = validateLegacy(gpu);
    domain(m);
    require(m.inputs==actual.inputs && m.bands==actual.bands && m.layers==actual.layers &&
            m.headerBytes==actual.headerBytes);
    ModelBytes out(128);
    put(out,0,0x4e425356); put(out,1,2); put(out,2,128); put(out,3,m.inputs);
    put(out,4,m.bands); put(out,5,m.layers.front().activation); put(out,6,m.dtype);
    put(out,7,unsigned(m.layers.size())); put(out,8,m.layers.front().inputs);
    for (unsigned i=0; i<3; ++i) {
        put(out,17+i,std::bit_cast<U32>(m.lower[i]));
        put(out,20+i,std::bit_cast<U32>(m.upper[i]));
    }
    size_t cursor = m.headerBytes/4;
    const unsigned size = m.dtype==1 ? 4 : 2;
    const auto row = [&](unsigned width) {
        const size_t start = out.size();
        out.resize(start+((width*size+15u)&~15u));
        for (unsigned i=0; i<width; ++i) {
            U32 bits = word(gpu,cursor+i);
            if (size==2) bits = toHalf(std::bit_cast<float>(bits));
            std::memcpy(out.data()+start+i*size,&bits,size);
        }
        cursor += (width+3u)&~3u;
    };
    for (size_t l=0; l<m.layers.size(); ++l) {
        const auto& layer = m.layers[l];
        require(layer.activation==(l+1==m.layers.size() ? 0 : m.layers.front().activation));
        put(out,9+l,layer.outputs);
        for (unsigned j=0; j<layer.outputs; ++j) row(layer.inputs);
        row(layer.outputs);
    }
    put(out,23,unsigned(out.size()-128));
    put(out,24,checksum(out));
    return out;
}
}
