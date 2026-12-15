#include "core/NeuralMetrics.hpp"
#include "editor/AssetIndex.hpp"
#include "sandbox/NeuralModel.hpp"
#include <bit>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <numbers>

namespace {
using Words = std::vector<std::uint32_t>;
void check(bool condition) {
    if (!condition) throw std::runtime_error("Neural reference check failed");
}

vsb::NeuralModel validate(const Words& words) {
    return vsb::validateModel(std::as_bytes(std::span(words)));
}

void reject(Words words) {
    try { (void)validate(words); }
    catch (const std::runtime_error&) { return; }
    throw std::runtime_error("Malformed model accepted");
}

void malformed(const Words& data) {
    auto model = validate(data);
    check(model.supportsSdfTraining() && model.layers.size() == 3 && model.headerBytes == 80 && model.bands == 2);
    check(model.layers[1].offset == 832 && model.layers[2].offset == 1920);
    for (auto [index, value] : std::initializer_list<std::pair<unsigned,unsigned>>{
        {0,0},{1,2},{2,76},{3,0},{3,9},{4,0},{5,9},{6,0xffffffff},{7,1},{8,11},
        {9,129},{10,4},{11,4},{12,15},{15,816},{19,1921},{20,0x7fc00000},
        {21,0x7f800000},{22,0xff800000},{30,1},{519,1}}) {
        auto changed = data;
        changed.at(index) = value;
        reject(changed);
    }
    auto changed = data;
    changed.push_back(0);
    reject(changed);
    changed[6] += 4;
    reject(changed);
    for (auto n : {0,7,8,19,519}) reject(Words(data.begin(), data.begin()+n));
    for (unsigned kind=0; kind<=3; ++kind) {
        changed = data;
        changed[10] = kind;
        check(validate(changed).layers[0].activation == kind);
    }
}

float forward(const Words& data, const vsb::NeuralModel& model, float x, float y) {
    std::vector<float> values{x,y};
    for (unsigned k=0; k<model.bands; ++k) {
        for (float p : {x,y}) {
            float theta = p * std::numbers::pi_v<float> * float(1u<<k);
            values.push_back(std::sin(theta));
            values.push_back(std::cos(theta));
        }
    }
    for (const auto& layer : model.layers) {
        const auto base = (model.headerBytes + layer.offset)/4;
        const auto stride = (layer.inputs+3)&~3u;
        const auto weight = [&](unsigned i) { return std::bit_cast<float>(data.at(base+i)); };
        std::vector<float> next;
        for (unsigned j=0; j<layer.outputs; ++j) {
            float a = weight(stride*layer.outputs+j);
            for (unsigned i=0; i<layer.inputs; ++i) a += values.at(i)*weight(stride*j+i);
            if (layer.activation == 1) a = std::max(a,0.0f);
            if (layer.activation == 2) a /= 1+std::exp(-a);
            if (layer.activation == 3) a = std::sin(a);
            next.push_back(a);
        }
        values = std::move(next);
    }
    return values.at(0);
}

void reference(const Words& data, const char* output) {
    const auto model = validate(data);
    std::vector<float> predictions;
    float mse = 0, gradient = 0;
    for (int i=0; i<256; ++i) {
        const float x = (float(i%16)+.5f)/8-1, y = (float(i/16)+.5f)/8-1;
        const float prediction = forward(data, model, x, y);
        predictions.push_back(prediction);
        const float e = prediction - (std::hypot(x-.13f,y+.09f)-.56f);
        mse += e*e/256;
        gradient += 2*e/256;
    }
    check(std::abs(mse-.18205427f)<1e-5f);
    // Independent finite difference and first Adam update for the linear output bias.
    const auto loss = [&](float bias) {
        auto changed = data;
        changed.at(516) = std::bit_cast<unsigned>(bias);
        double sum = 0;
        for (int i=0; i<256; ++i) {
            const float x = (float(i%16)+.5f)/8-1, y = (float(i/16)+.5f)/8-1;
            double e = forward(changed,model,x,y) - (std::hypot(x-.13f,y+.09f)-.56f);
            sum += e*e;
        }
        return sum/256;
    };
    check(std::abs((loss(.001f)-loss(-.001f))/.002-gradient)<1e-4);
    const float m = .1f*gradient, v = .001f*gradient*gradient;
    const float bias = -.01f*(m/.1f)/(std::sqrt(v/.001f)+1e-8f);
    check(std::abs(bias-.01f)<1e-6f && loss(bias)<mse);
    if (output) {
        std::ofstream file(output, std::ios::binary);
        file.write(reinterpret_cast<const char*>(predictions.data()), 256*sizeof(float));
        check(file.good());
    }
    std::cout << "CPU FP32 MSE " << mse << ", dBias " << gradient << ", Adam bias " << bias << '\n';
}
}

int main(int argc, char** argv) try {
    std::ifstream input(VSB_MODEL, std::ios::binary);
    Words data(520);
    input.read(reinterpret_cast<char*>(data.data()), 2080);
    check(input.good() && input.peek() == EOF);
    const std::string mode = argc>1 ? argv[1] : "reference";
    if (mode == "format") malformed(data);
    else if (mode == "assets") {
        check(vsb::assetKind("test folder/model.vsbnn") == vsb::AssetKind::neural);
        check(std::string_view(vsb::neuralBadge) == "MLP");
    } else if (mode == "metrics") {
        vsb::NeuralMetrics m{7,.25f,.125f,-1,1,0,0,2};
        auto json = m.compact();
        check(json.size()==15 && json["step"]==7 && json["loss"]==.25 && json["nan_inf_count"]==0);
        check(json.dump().size()<384 && !json.contains("weights"));
        m.loss = std::numeric_limits<float>::infinity();
        check(nlohmann::json::parse(m.compact().dump())["loss"].is_null());
    } else if (mode == "v2") {
        vsb::NeuralModel m{};
        auto gpu = vsb::decodeModel(std::as_bytes(std::span(data)),m);
        const auto v2 = vsb::encodeModel(gpu,m);
        check(v2.size()==2128 && vsb::decodeModel(v2,m)==gpu);
        auto bad = [](const vsb::ModelBytes& bytes) {
            try { (void)vsb::validateModel(bytes); }
            catch (const std::runtime_error&) { return; }
            throw std::runtime_error("Accepted invalid v2");
        };
        for (size_t n=0; n<v2.size(); ++n)
            bad(vsb::ModelBytes(v2.begin(),v2.begin()+n));
        for (unsigned i : {0,4,8,12,16,20,24,28,32,36,68,92,96,100,128,2127}) {
            auto changed = v2;
            changed[i] ^= std::byte{1};
            bad(changed);
        }
        // Recompute CRC so these cases exercise the structural checks.
        for (auto [offset,value] : std::initializer_list<std::pair<unsigned,unsigned>>{
            {12,4},{16,9},{20,4},{24,0},{28,9},{32,11},{36,129},{52,1},
            {68,0x40000000},{76,1},{80,0x7fc00000},{100,1},{128,0x7f800000},{168,1}}) {
            auto changed = v2;
            std::memcpy(changed.data()+offset,&value,4);
            std::fill_n(changed.begin()+96,4,std::byte{});
            unsigned crc = ~0u;
            for (auto byte : changed) {
                crc ^= std::to_integer<unsigned>(byte);
                for (int j=0; j<8; ++j) crc = (crc>>1) ^ ((crc&1) ? 0xedb88320u : 0u);
            }
            crc = ~crc;
            std::memcpy(changed.data()+96,&crc,4);
            bad(changed);
        }
        m.dtype = 2;
        auto half = vsb::encodeModel(gpu,m);
        auto decoded = vsb::decodeModel(half,m);
        check(m.dtype==2 && half.size()<v2.size() && vsb::encodeModel(decoded,m)==half);
        Words xyz{0x4e425356,1,48,1,3,0,32,0,3,1,0,0,0x3f800000,0xbc000000,0x33800000,0,0x80000000,0,0,0};
        gpu = vsb::decodeModel(std::as_bytes(std::span(xyz)),m);
        m.lower[2] = -3;
        m.upper[2] = 4;
        for (auto dtype : {1u,2u}) {
            m.dtype = dtype;
            auto file = vsb::encodeModel(gpu,m);
            check(vsb::decodeModel(file,m)==gpu && m.lower[2]==-3 && m.upper[2]==4 &&
                  m.inputs==3 && !m.supportsSdfTraining());
        }
    } else reference(data,argc>2 ? argv[2] : nullptr);
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
