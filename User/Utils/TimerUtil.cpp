/* TimerUtil 现在全部是 inline 实现，时基走 FreeRTOS tick，这里不再需要静态成员定义。
   保留文件只是为了不让既有构建配置里"User/Utils"这条目录少东西。 */
#include "TimerUtil.hpp"
