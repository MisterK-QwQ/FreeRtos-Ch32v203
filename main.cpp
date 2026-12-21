#include "FreeRTOS.h"
#include "task.h"

#include "Io/Board.hpp"
#include "Utils/Fault.hpp"

int main() {
    Board::Init();
    Board::StartTasks();
    vTaskStartScheduler();

    Fault::Panic (Fault::Code::SchedulerFailed, __LINE__);
}
