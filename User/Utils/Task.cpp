#include "Task.hpp"

#include "Serial.hpp"

namespace {

StaticTask_t idleTask{};
alignas(portBYTE_ALIGNMENT) StackType_t idleStack[configMINIMAL_STACK_SIZE]{};

#if configUSE_TIMERS
StaticTask_t timerTask{};
alignas(portBYTE_ALIGNMENT) StackType_t timerStack[configTIMER_TASK_STACK_DEPTH]{};
#endif

}  // namespace

extern "C" void vApplicationGetIdleTaskMemory (StaticTask_t **task, StackType_t **stack,
                                               uint32_t *stackWords) {
    *task = &idleTask;
    *stack = idleStack;
    *stackWords = configMINIMAL_STACK_SIZE;
}

#if configUSE_TIMERS
extern "C" void vApplicationGetTimerTaskMemory (StaticTask_t **task, StackType_t **stack,
                                                uint32_t *stackWords) {
    *task = &timerTask;
    *stack = timerStack;
    *stackWords = configTIMER_TASK_STACK_DEPTH;
}
#endif

extern "C" void vApplicationStackOverflowHook (TaskHandle_t task, char *name) {
    // Without the name the panic line cannot tell which task blew its stack.
    Serial::Str ("[stack] overflow task=");
    Serial::Str ((name != nullptr) ? name : "?");
    Serial::Str (" free=");
    Serial::Dec (static_cast<uint32_t> (uxTaskGetStackHighWaterMark (task)));
    Serial::Str (" words\r\n");
    Fault::Panic (Fault::Code::StackOverflow, __LINE__);
}
