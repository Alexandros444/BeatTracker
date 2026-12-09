#include "BeatThisModel.h"

#include <onnxruntime_cxx_api.h>

#include <algorithm>
#include <array>

namespace bt
{
namespace
{
    Ort::Env& ortEnv()
    {
        static Ort::Env env { ORT_LOGGING_LEVEL_WARNING, "BeatTracker" };
        return env;
    }
} // namespace

struct BeatThisModel::Impl
{
    std::unique_ptr<Ort::Session> session;
    std::string inputName;
    std::string beatName, downbeatName;
    Ort::MemoryInfo memory = Ort::MemoryInfo::CreateCpu (OrtArenaAllocator, OrtMemTypeDefault);
};

BeatThisModel::BeatThisModel() : impl (std::make_unique<Impl>()) {}
BeatThisModel::~BeatThisModel() = default;

std::unique_ptr<BeatThisModel> BeatThisModel::load (const std::filesystem::path& modelFile,
                                                    int threads,
                                                    std::string& error)
{
    try
    {
        std::unique_ptr<BeatThisModel> model (new BeatThisModel());
        Ort::SessionOptions options;
        options.SetIntraOpNumThreads (std::max (1, threads));
        options.SetInterOpNumThreads (1);
        options.SetGraphOptimizationLevel (GraphOptimizationLevel::ORT_ENABLE_ALL);

        model->impl->session = std::make_unique<Ort::Session> (ortEnv(), modelFile.c_str(), options);
        auto& session = *model->impl->session;

        Ort::AllocatorWithDefaultOptions allocator;
        if (session.GetInputCount() != 1 || session.GetOutputCount() < 2)
        {
            error = "Unexpected model signature (want 1 input and 2 outputs)";
            return nullptr;
        }
        model->impl->inputName = session.GetInputNameAllocated (0, allocator).get();

        std::vector<std::string> outputs;
        for (size_t i = 0; i < session.GetOutputCount(); ++i)
            outputs.emplace_back (session.GetOutputNameAllocated (i, allocator).get());

        auto find = [&] (const std::string& wanted, size_t fallback) {
            auto it = std::find (outputs.begin(), outputs.end(), wanted);
            return it != outputs.end() ? *it : outputs[fallback];
        };
        model->impl->beatName = find ("beat", 0);
        model->impl->downbeatName = find ("downbeat", 1);
        return model;
    }
    catch (const Ort::Exception& e)
    {
        error = e.what();
        return nullptr;
    }
}

bool BeatThisModel::run (const float* spect, int frames, int mels,
                         std::vector<float>& beatLogits,
                         std::vector<float>& downbeatLogits,
                         std::string& error)
{
    try
    {
        const std::array<int64_t, 3> shape { 1, frames, mels };
        auto input = Ort::Value::CreateTensor<float> (impl->memory,
                                                      const_cast<float*> (spect),
                                                      (size_t) frames * (size_t) mels,
                                                      shape.data(), shape.size());

        const char* inputNames[] = { impl->inputName.c_str() };
        const char* outputNames[] = { impl->beatName.c_str(), impl->downbeatName.c_str() };
        auto outputs = impl->session->Run (Ort::RunOptions { nullptr }, inputNames, &input, 1, outputNames, 2);

        auto copyOut = [frames] (Ort::Value& value, std::vector<float>& dest) {
            const auto count = value.GetTensorTypeAndShapeInfo().GetElementCount();
            const float* data = value.GetTensorData<float>();
            dest.assign (data, data + std::min<size_t> (count, (size_t) frames));
        };
        copyOut (outputs[0], beatLogits);
        copyOut (outputs[1], downbeatLogits);
        return true;
    }
    catch (const Ort::Exception& e)
    {
        error = e.what();
        return false;
    }
}

std::vector<int> pickPeaks (const std::vector<float>& logits, float threshold, int radius)
{
    std::vector<int> maxima;
    const int n = (int) logits.size();
    for (int i = 0; i < n; ++i)
    {
        const float v = logits[(size_t) i];
        if (v <= threshold)
            continue;

        bool isMax = true;
        for (int j = std::max (0, i - radius); j <= std::min (n - 1, i + radius) && isMax; ++j)
            isMax = logits[(size_t) j] <= v;
        if (isMax)
            maxima.push_back (i);
    }

    // Collapse runs of adjacent maxima (plateaus) to their middle frame.
    std::vector<int> peaks;
    for (size_t i = 0; i < maxima.size();)
    {
        size_t j = i;
        while (j + 1 < maxima.size() && maxima[j + 1] - maxima[j] == 1)
            ++j;
        peaks.push_back ((maxima[i] + maxima[j]) / 2);
        i = j + 1;
    }
    return peaks;
}
} // namespace bt
