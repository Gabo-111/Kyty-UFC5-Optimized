#include "graphics/host_gpu/renderer/masterSemaphore.h"

#include "common/assert.h"
#include "common/debugCounters.h"
#include "graphics/guest_gpu/graphicsRun.h"
#include "graphics/host_gpu/graphicContext.h"

#include <chrono>

namespace Libs::Graphics {

MasterSemaphore::MasterSemaphore(GraphicContext& graphics): m_graphics(graphics) {
	vk::SemaphoreTypeCreateInfo type_info {};
	type_info.semaphoreType = vk::SemaphoreType::eTimeline;
	type_info.initialValue  = 0;

	vk::SemaphoreCreateInfo create_info {};
	create_info.pNext = &type_info;

	const auto result = m_graphics.device.createSemaphore(&create_info, nullptr, &m_semaphore);
	EXIT_NOT_IMPLEMENTED(result != vk::Result::eSuccess || m_semaphore == nullptr);
}

MasterSemaphore::~MasterSemaphore() {
	m_graphics.device.destroySemaphore(m_semaphore, nullptr);
}

void MasterSemaphore::Refresh() {
	uint64_t   counter = 0;
	const auto result  = m_graphics.device.getSemaphoreCounterValue(m_semaphore, &counter);
	EXIT_NOT_IMPLEMENTED(result != vk::Result::eSuccess);

	auto known = m_gpu_tick.load(std::memory_order_acquire);
	while (known < counter &&
	       !m_gpu_tick.compare_exchange_weak(known, counter, std::memory_order_release,
	                                         std::memory_order_relaxed)) {
	}
}

void MasterSemaphore::Wait(uint64_t tick) {
	if (IsFree(tick)) {
		return;
	}
	Refresh();
	if (IsFree(tick)) {
		return;
	}

	vk::SemaphoreWaitInfo wait_info {};
	wait_info.semaphoreCount = 1;
	wait_info.pSemaphores    = &m_semaphore;
	wait_info.pValues        = &tick;

	// Waits on the guest GPU thread stall command translation; other threads (present pacing,
	// interrupt delivery) wait by design. Count them apart so the overlay tells which it is.
	const bool on_gpu_thread = Common::DebugCounters::Enabled() && GuestGpu::IsGpuThread();
	const auto gpu_thread_start =
	    on_gpu_thread ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point {};
	{
		Common::DebugCounters::ScopedTimer timer(Common::DebugCounters::Counter::GpuWaits,
		                                         Common::DebugCounters::Counter::GpuWaitNs);
		const auto result = m_graphics.device.waitSemaphores(&wait_info, UINT64_MAX);
		EXIT_NOT_IMPLEMENTED(result != vk::Result::eSuccess);
	}
	if (on_gpu_thread) {
		using Common::DebugCounters::Counter;
		using Common::DebugCounters::WaitReason;
		const auto elapsed = static_cast<uint64_t>(
		    std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() -
		                                                         gpu_thread_start)
		        .count());
		Common::DebugCounters::Add(Counter::GpuThreadWaits);
		Common::DebugCounters::Add(Counter::GpuThreadWaitNs, elapsed);
		switch (Common::DebugCounters::CurrentWaitReason()) {
			case WaitReason::Readback:
				Common::DebugCounters::Add(Counter::GpuThreadReadbackWaitNs, elapsed);
				break;
			case WaitReason::Occlusion:
				Common::DebugCounters::Add(Counter::GpuThreadOcclusionWaitNs, elapsed);
				break;
			case WaitReason::Other: break;
		}
	}
	Refresh();
}

} // namespace Libs::Graphics
