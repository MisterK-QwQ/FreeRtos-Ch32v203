#pragma once

namespace Board {

/// Initialize board resources in the order required by their consumers.
void Init();

/// Create the tasks that run automatically when the scheduler starts.
void StartTasks();

}  // namespace Board
