#include "voicehost/Onnx.h"

// Nothing of ORT runs until Runtime's constructor calls Ort::InitApi(): see Onnx.h.
#define ORT_API_MANUAL_INIT
#include <onnxruntime_cxx_api.h>
#undef ORT_API_MANUAL_INIT

#include <algorithm>
#include <cstdlib>
#include <map>
#include <mutex>
#include <stdexcept>

namespace label::voicehost::onnx
{

void disableTelemetryBeforeLoading()
{
   #if JUCE_WINDOWS
    _putenv_s ("ORT_DISABLE_TELEMETRY", "1");
   #else
    setenv ("ORT_DISABLE_TELEMETRY", "1", 1);
   #endif
}

size_t Tensor::elements() const
{
    size_t n = 1;

    for (auto d : shape)
    {
        if (d < 0)
            throw std::runtime_error ("tensor \"" + name + "\" has a negative size");
        n *= (size_t) d;
    }

    return n;
}

namespace
{
    size_t bytesPer (Tensor::Type t)
    {
        switch (t)
        {
            case Tensor::Type::float32: return sizeof (float);
            case Tensor::Type::int64:   return sizeof (int64_t);
            case Tensor::Type::boolean: return sizeof (bool);
        }
        return 1;
    }

    ONNXTensorElementDataType ortType (Tensor::Type t)
    {
        switch (t)
        {
            case Tensor::Type::float32: return ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT;
            case Tensor::Type::int64:   return ONNX_TENSOR_ELEMENT_DATA_TYPE_INT64;
            case Tensor::Type::boolean: return ONNX_TENSOR_ELEMENT_DATA_TYPE_BOOL;
        }
        return ONNX_TENSOR_ELEMENT_DATA_TYPE_UNDEFINED;
    }
}

struct Runtime::Impl
{
    Ort::Env env { nullptr };
    std::mutex lock; // one run at a time per helper for now (step 5 decides more)
    std::map<juce::String, std::unique_ptr<Ort::Session>> sessions;
    int threads = 2;

    Ort::Session& sessionFor (const juce::File& model)
    {
        const auto key = model.getFullPathName();

        if (auto it = sessions.find (key); it != sessions.end())
            return *it->second;

        if (! model.existsAsFile())
            throw std::runtime_error ("The model " + model.getFullPathName().toStdString() + " is missing.");

        Ort::SessionOptions options;
        options.SetIntraOpNumThreads (threads);
        options.SetInterOpNumThreads (1);
        options.SetGraphOptimizationLevel (GraphOptimizationLevel::ORT_ENABLE_ALL);

       #if JUCE_WINDOWS
        auto session = std::make_unique<Ort::Session> (env, model.getFullPathName().toWideCharPointer(), options);
       #else
        auto session = std::make_unique<Ort::Session> (env, model.getFullPathName().toRawUTF8(), options);
       #endif

        auto& s = *session;
        sessions[key] = std::move (session);
        return s;
    }
};

Runtime::Runtime (int threads) : impl (std::make_unique<Impl>())
{
    disableTelemetryBeforeLoading();

    try
    {
        // The first ORT call: on Windows this is where the (delay-loaded) library loads.
        const auto* base = OrtGetApiBase();
        const auto* api = base != nullptr ? base->GetApi (ORT_API_VERSION) : nullptr;

        if (api == nullptr)
            throw std::runtime_error ("ONNX Runtime is older than Label needs (API " + std::to_string (ORT_API_VERSION) + ").");

        Ort::InitApi (api);
        impl->env = Ort::Env (ORT_LOGGING_LEVEL_WARNING, "LabelVoiceHost");
        impl->env.DisableTelemetryEvents();
        eventsOff = true;
        impl->threads = juce::jmax (1, threads);
    }
    catch (const Ort::Exception& e)
    {
        throw std::runtime_error (std::string ("ONNX Runtime didn't start: ") + e.what());
    }
}

Runtime::~Runtime() = default;

std::string Runtime::version() const
{
    return OrtGetApiBase()->GetVersionString();
}

std::vector<Tensor> Runtime::run (const juce::File& model, const std::vector<Tensor>& inputs)
{
    const std::scoped_lock sl (impl->lock);

    try
    {
        auto& session = impl->sessionFor (model);
        Ort::AllocatorWithDefaultOptions allocator;

        // The model's own input names: every one must be given, and nothing else.
        std::vector<std::string> wanted;
        for (size_t i = 0; i < session.GetInputCount(); ++i)
            wanted.emplace_back (session.GetInputNameAllocated (i, allocator).get());

        for (const auto& name : wanted)
        {
            if (std::none_of (inputs.begin(), inputs.end(), [&] (const Tensor& t) { return t.name == name; }))
                throw std::runtime_error ("The model " + model.getFileName().toStdString() + " needs an input \"" + name + "\".");
        }

        const auto memory = Ort::MemoryInfo::CreateCpu (OrtArenaAllocator, OrtMemTypeDefault);
        std::vector<Ort::Value> values;
        std::vector<const char*> names;

        for (const auto& t : inputs)
        {
            if (std::find (wanted.begin(), wanted.end(), t.name) == wanted.end())
                throw std::runtime_error ("The model " + model.getFileName().toStdString() + " has no input \"" + t.name + "\".");

            const auto bytes = t.elements() * bytesPer (t.type);

            if (bytes != t.data.getSize())
                throw std::runtime_error ("Input \"" + t.name + "\" has " + std::to_string (t.data.getSize()) + " bytes for its shape's "
                                          + std::to_string (bytes) + ".");

            values.push_back (Ort::Value::CreateTensor (memory, const_cast<void*> (t.data.getData()), bytes,
                                                        t.shape.data(), t.shape.size(), ortType (t.type)));
            names.push_back (t.name.c_str());
        }

        std::vector<std::string> outputNames;
        for (size_t i = 0; i < session.GetOutputCount(); ++i)
            outputNames.emplace_back (session.GetOutputNameAllocated (i, allocator).get());

        std::vector<const char*> outputs;
        for (const auto& n : outputNames)
            outputs.push_back (n.c_str());

        auto results = session.Run (Ort::RunOptions { nullptr }, names.data(), values.data(), values.size(), outputs.data(), outputs.size());

        std::vector<Tensor> out;

        for (size_t i = 0; i < results.size(); ++i)
        {
            auto info = results[i].GetTensorTypeAndShapeInfo();
            Tensor t;
            t.name = outputNames[i];
            t.shape = info.GetShape();

            switch (info.GetElementType())
            {
                case ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT: t.type = Tensor::Type::float32; break;
                case ONNX_TENSOR_ELEMENT_DATA_TYPE_INT64: t.type = Tensor::Type::int64; break;
                case ONNX_TENSOR_ELEMENT_DATA_TYPE_BOOL:  t.type = Tensor::Type::boolean; break;
                default: throw std::runtime_error ("Output \"" + t.name + "\" has a type Label doesn't read.");
            }

            t.data.replaceAll (results[i].GetTensorRawData(), t.elements() * bytesPer (t.type));
            out.push_back (std::move (t));
        }

        return out;
    }
    catch (const Ort::Exception& e)
    {
        throw std::runtime_error ("Running " + model.getFileName().toStdString() + " failed: " + e.what());
    }
}

std::vector<std::string> Runtime::inputNames (const juce::File& model)
{
    const std::scoped_lock sl (impl->lock);

    try
    {
        auto& session = impl->sessionFor (model);
        Ort::AllocatorWithDefaultOptions allocator;
        std::vector<std::string> names;

        for (size_t i = 0; i < session.GetInputCount(); ++i)
            names.emplace_back (session.GetInputNameAllocated (i, allocator).get());

        return names;
    }
    catch (const Ort::Exception& e)
    {
        throw std::runtime_error ("Loading " + model.getFileName().toStdString() + " failed: " + e.what());
    }
}

void Runtime::forget (const juce::File& model)
{
    const std::scoped_lock sl (impl->lock);
    impl->sessions.erase (model.getFullPathName());
}

} // namespace label::voicehost::onnx
