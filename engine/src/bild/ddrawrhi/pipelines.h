#pragma once

#include <nvrhi/nvrhi.h>

// Every pipeline of this backend, by what it is: whoever wants one asks here instead of the device, and two who want the same get the same.
//
// The card compiles a pipeline when it is made, 10 to 150 ms apiece the first time (a new version of ours, another driver), and the game stood
// still for each of them in the middle of the world. So those the world will want are made ahead, on a thread of their own, while the start
// page is on the screen (Context's lock is not needed: NVRHI's own are enough).
namespace DDrawRhi::Pipelines
{
    // The one there is; one that is being made right now is waited for (it has a head start); otherwise it is made here and now.
    nvrhi::GraphicsPipelineHandle get(const nvrhi::GraphicsPipelineDesc& desc, const nvrhi::FramebufferInfo& info);
    nvrhi::ComputePipelineHandle get(const nvrhi::ComputePipelineDesc& desc);

    // To be made ahead, in this order.
    void expect(const nvrhi::GraphicsPipelineDesc& desc, const nvrhi::FramebufferInfo& info);
    void expect(const nvrhi::ComputePipelineDesc& desc);
    // Begins with them.
    void makeExpected();
}
