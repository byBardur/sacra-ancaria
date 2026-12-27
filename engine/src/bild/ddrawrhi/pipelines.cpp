// The backend's pipelines, and those made ahead (pipelines.h).
#include "ddrawrhi/pipelines.h"
#include "log.h"
#include "rhi/rhi.h"
#include "settings/config/debug.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <list>
#include <mutex>
#include <string>
#include <thread>

namespace DDrawRhi::Pipelines
{
    namespace
    {
        using Clock = std::chrono::steady_clock;

        // Taken: somebody makes it right now. Failed is made again by whoever asks, who has something to say about it.
        enum class Stage : uint8_t { Waits, Taken, Made, Failed };

        struct Draw
        {
            nvrhi::GraphicsPipelineDesc desc;
            nvrhi::FramebufferInfo targets;
            nvrhi::GraphicsPipelineHandle made;
            Stage stage = Stage::Waits;
        };
        struct Pass
        {
            nvrhi::ComputePipelineDesc desc;
            nvrhi::ComputePipelineHandle made;
            Stage stage = Stage::Waits;
        };

        // Never freed: at the end of the process the device is gone before these would be. Lists: an entry stays where it is.
        struct State
        {
            std::mutex lock;
            std::condition_variable done;
            std::list<Draw> draws;
            std::list<Pass> passes;
            // To be made ahead, one after the other.
            struct Expected
            {
                Draw* draw = nullptr;
                Pass* pass = nullptr;
            };
            std::list<Expected> expected;
            std::thread worker;
            bool working = false;
        };
        State& g = *new State;

        double since(Clock::time_point t) { return std::chrono::duration<double, std::milli>(Clock::now() - t).count(); }

        bool same(const nvrhi::BindingLayoutVector& a, const nvrhi::BindingLayoutVector& b)
        {
            return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin());
        }

        bool same(const nvrhi::DepthStencilState::StencilOpDesc& a, const nvrhi::DepthStencilState::StencilOpDesc& b)
        {
            return a.failOp == b.failOp && a.depthFailOp == b.depthFailOp && a.passOp == b.passOp && a.stencilFunc == b.stencilFunc;
        }

        // All that this backend ever sets of them.
        bool same(const nvrhi::GraphicsPipelineDesc& a, const nvrhi::GraphicsPipelineDesc& b)
        {
            const nvrhi::BlendState &x = a.renderState.blendState, &y = b.renderState.blendState;
            const nvrhi::DepthStencilState &d = a.renderState.depthStencilState, &e = b.renderState.depthStencilState;
            const nvrhi::RasterState &r = a.renderState.rasterState, &s = b.renderState.rasterState;
            return a.VS == b.VS && a.PS == b.PS && a.inputLayout == b.inputLayout && a.primType == b.primType && same(a.bindingLayouts, b.bindingLayouts) &&
                x.alphaToCoverageEnable == y.alphaToCoverageEnable && std::equal(std::begin(x.targets), std::end(x.targets), std::begin(y.targets)) &&
                d.depthTestEnable == e.depthTestEnable && d.depthWriteEnable == e.depthWriteEnable && d.depthFunc == e.depthFunc &&
                d.stencilEnable == e.stencilEnable && d.stencilReadMask == e.stencilReadMask && d.stencilWriteMask == e.stencilWriteMask &&
                d.stencilRefValue == e.stencilRefValue && d.dynamicStencilRef == e.dynamicStencilRef && same(d.frontFaceStencil, e.frontFaceStencil) && same(d.backFaceStencil, e.backFaceStencil) &&
                r.fillMode == s.fillMode && r.cullMode == s.cullMode && r.frontCounterClockwise == s.frontCounterClockwise &&
                r.depthClipEnable == s.depthClipEnable && r.scissorEnable == s.scissorEnable && r.multisampleEnable == s.multisampleEnable &&
                r.antialiasedLineEnable == s.antialiasedLineEnable && r.depthBias == s.depthBias && r.depthBiasClamp == s.depthBiasClamp &&
                r.slopeScaledDepthBias == s.slopeScaledDepthBias;
        }

        // Under the lock.
        Draw& entry(const nvrhi::GraphicsPipelineDesc& desc, const nvrhi::FramebufferInfo& info)
        {
            const auto it = std::find_if(g.draws.begin(), g.draws.end(), [&](const Draw& d) { return d.targets == info && same(d.desc, desc); });
            return it != g.draws.end() ? *it : g.draws.emplace_back(Draw{desc, info, nullptr, Stage::Waits});
        }
        Pass& entry(const nvrhi::ComputePipelineDesc& desc)
        {
            const auto it = std::find_if(g.passes.begin(), g.passes.end(), [&](const Pass& p) { return p.desc.CS == desc.CS && same(p.desc.bindingLayouts, desc.bindingLayouts); });
            return it != g.passes.end() ? *it : g.passes.emplace_back(Pass{desc, nullptr, Stage::Waits});
        }

        nvrhi::GraphicsPipelineHandle make(const Draw& d) { return Rhi::device()->createGraphicsPipeline(d.desc, d.targets); }
        nvrhi::ComputePipelineHandle make(const Pass& p) { return Rhi::device()->createComputePipeline(p.desc); }

        std::string name(const Draw& d)
        {
            return std::string(d.desc.VS ? d.desc.VS->getDesc().debugName : "") + " " + (d.desc.PS ? d.desc.PS->getDesc().debugName : "");
        }
        std::string name(const Pass& p) { return p.desc.CS ? p.desc.CS->getDesc().debugName : ""; }

        // Makes it on this thread: an entry nobody has taken yet, the lock held (and held again at the end).
        template <class Entry>
        double fill(Entry& e, std::unique_lock<std::mutex>& lock)
        {
            e.stage = Stage::Taken;
            lock.unlock();
            const Clock::time_point begun = Clock::now();
            auto made = make(e);
            const double ms = since(begun);
            lock.lock();
            e.made = std::move(made);
            e.stage = e.made ? Stage::Made : Stage::Failed;
            g.done.notify_all();
            return ms;
        }

        template <class Entry>
        auto take(Entry& e, std::unique_lock<std::mutex>& lock)
        {
            const char* how = nullptr;
            const Clock::time_point begun = Clock::now();
            if (e.stage == Stage::Taken)
            {
                how = "waited for";
                if (g.working)
                {
                    SetThreadPriority(g.worker.native_handle(), THREAD_PRIORITY_ABOVE_NORMAL);
                }
                g.done.wait(lock, [&e] { return e.stage != Stage::Taken; });
            }
            else if (e.stage != Stage::Made)
            {
                how = "made on the spot";
                fill(e, lock);
            }
            auto made = e.made;
            lock.unlock();
            if (const double ms = since(begun); how && Config::debug.d3dStats)
            {
                LOG("NVRHI backend: a pipeline {}, {:.1f} ms: {}", how, ms, name(e));
            }
            return made;
        }

        void work()
        {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            const Clock::time_point begun = Clock::now();
            int made = 0, failed = 0;
            double longest = 0.0;
            std::unique_lock lock(g.lock);
            while (!g.expected.empty())
            {
                const State::Expected next = g.expected.front();
                g.expected.pop_front();
                const auto one = [&](auto& e) {
                    if (e.stage == Stage::Waits)
                    {
                        longest = std::max(longest, fill(e, lock));
                        ++(e.made ? made : failed);
                    }
                };
                next.draw ? one(*next.draw) : one(*next.pass);
                SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);    // somebody may have hurried it
            }
            g.working = false;
            lock.unlock();
            LOG("NVRHI backend: {} pipelines made ahead in {:.0f} ms, the slowest took {:.0f} ms{}", made, since(begun), longest,
                failed ? "; " + std::to_string(failed) + " could not be made" : "");
        }
    }

    nvrhi::GraphicsPipelineHandle get(const nvrhi::GraphicsPipelineDesc& desc, const nvrhi::FramebufferInfo& info)
    {
        std::unique_lock lock(g.lock);
        return take(entry(desc, info), lock);
    }

    nvrhi::ComputePipelineHandle get(const nvrhi::ComputePipelineDesc& desc)
    {
        std::unique_lock lock(g.lock);
        return take(entry(desc), lock);
    }

    void expect(const nvrhi::GraphicsPipelineDesc& desc, const nvrhi::FramebufferInfo& info)
    {
        std::scoped_lock lock(g.lock);
        if (Draw& d = entry(desc, info); d.stage == Stage::Waits)
        {
            g.expected.push_back({&d, nullptr});
        }
    }

    void expect(const nvrhi::ComputePipelineDesc& desc)
    {
        std::scoped_lock lock(g.lock);
        if (Pass& p = entry(desc); p.stage == Stage::Waits)
        {
            g.expected.push_back({nullptr, &p});
        }
    }

    void makeExpected()
    {
        std::scoped_lock lock(g.lock);
        if (g.working || g.expected.empty())
        {
            return;
        }
        if (g.worker.joinable())
        {
            g.worker.detach();      // it has finished
        }
        try
        {
            g.worker = std::thread(&work);
            g.working = true;
        }
        catch (const std::system_error&)    // no room for one more thread: each is made when it is wanted
        {
            g.expected.clear();
        }
    }
}
