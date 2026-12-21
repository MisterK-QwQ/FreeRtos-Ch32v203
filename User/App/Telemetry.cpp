#include "Telemetry.hpp"

#include "Io/Expands/Esp8266.hpp"
#include "Utils/JsonTool.hpp"
#include "Utils/LineTool.hpp"
#include "Utils/Serial.hpp"
#include "Utils/TimerUtil.hpp"

#include <string.h>

namespace Telemetry {
namespace {

#if JSON_TOOL_ENABLE_PARSE && JSON_TOOL_ENABLE_WRITE && LINE_TOOL_ENABLE

enum class EspEvent : uint8_t { Unknown, Boot, Stations };

struct EspStatus {
    EspEvent event = EspEvent::Unknown;
    uint32_t stations = 0;
    bool esp8266 = false;
    bool hasStations = false;
    uint8_t fields = 0;
    bool duplicate = false;
};

template <size_t N>
bool Equals (JsonTool::Slice text, const char (&expected)[N]) {
    return text.length == N - 1 && memcmp (text.data, expected, N - 1) == 0;
}

// The echo object and its buffer live in .bss on purpose: a 256-byte stack
// object here was enough to overflow the whole task stack.
char echo_buffer[256] = {};
JsonTool::ObjectWriter echo{echo_buffer, sizeof echo_buffer, /*pretty=*/true};

struct ParseContext {
    EspStatus *status;
    bool echoed = true;
};

// Echo every parsed field with its original value. This is a private debug
// UART, so nothing is masked here.
void Echo (ParseContext &parse, JsonTool::Slice key, JsonTool::Type type, JsonTool::Slice value) {
    const bool ok = type == JsonTool::Type::String
        ? echo.AddString (key, value)
        : echo.AddRaw (key, value);
    if (!ok) parse.echoed = false;
}

void ReadStatusField (void *context, JsonTool::Slice key, JsonTool::Type type,
                      JsonTool::Slice value) {
    auto &parse = *static_cast<ParseContext *> (context);
    auto &status = *parse.status;
    Echo (parse, key, type, value);
    uint8_t field = 0;
    if (Equals (key, "ev")) {
        field = 1;
        if (type == JsonTool::Type::String && Equals (value, "boot")) status.event = EspEvent::Boot;
        if (type == JsonTool::Type::String && Equals (value, "sta")) status.event = EspEvent::Stations;
    } else if (Equals (key, "board")) {
        field = 2;
        status.esp8266 = type == JsonTool::Type::String && Equals (value, "ESP8266");
    } else if (Equals (key, "num")) {
        field = 4;
        status.hasStations = type == JsonTool::Type::Number
            && JsonTool::ReadUint (value, status.stations) && status.stations <= UINT8_MAX;
    } else return;
    if ((status.fields & field) != 0) status.duplicate = true;
    status.fields |= field;
}

// Frames that could not be parsed, dumped on the 500 ms heartbeat.
uint32_t rejectedFrames = 0;

void PrintStations (uint32_t count) {
    Serial::Str ("[esp8266] stations=");
    Serial::Dec (count);
    Serial::Str ("\r\n");

    Serial::Str ("{\"ev\":\"sta\",\"num\":");
    Serial::Dec (count);
    Serial::Str ("}\r\n");
}

void HandleEspStatus (std::string_view line) {
    // The portal reports station changes on its diagnostic UART as text.
    constexpr std::string_view stationLog = "[STA] stations: ";
    if (line.substr (0, stationLog.size()) == stationLog) {
        line.remove_prefix (stationLog.size());
        uint32_t count = 0;
        if (JsonTool::ReadUint ({line.data(), line.size()}, count)
            && count <= UINT8_MAX) {
            PrintStations (count);
        } else {
            ++rejectedFrames;
        }
        return;
    }

    if (!echo.Clear()) return;
    EspStatus status;
    ParseContext parse{&status};
    if (!JsonTool::ParseObject ({line.data(), line.size()}, ReadStatusField, &parse)
        || status.duplicate || !parse.echoed) {
        ++rejectedFrames;
        return;
    }

    Serial::Str ("[esp8266] json=");
    Serial::Str (echo.View().data);
    Serial::Str ("\r\n");

    if (status.event == EspEvent::Boot && status.esp8266) {
        Serial::Str ("[esp8266] boot\r\n");
    } else if (status.event == EspEvent::Stations && status.hasStations) {
        PrintStations (status.stations);
    }
}

class EspStatusReader {
  public:
    void Poll() {
        uint8_t bytes[128];
        const size_t count = Esp8266::Read (bytes, sizeof bytes);
        for (size_t i = 0; i < count; ++i) {
            std::string_view line;
            if (reader_.Push (static_cast<char> (bytes[i]), line) == LineTool::Result::Line) {
                HandleEspStatus (line);
            }
        }
    }

  private:
    // 128-byte frames plus CR and LF need 130 bytes of room, not 128.
    char line_[160]{};
    LineTool::Reader reader_{line_, sizeof line_};
};

// One ESP stream, one reader: keeping it out of the task frame saves 160 bytes
// of a stack that is sized in words, not kilobytes.
EspStatusReader receiver;

#endif

}  // namespace

void Run (Context *context) {
    // 5 ms tick + 500 ms heartbeat cadence.
    TimerUtil heartbeat;
    TickType_t wake = xTaskGetTickCount();

    for (;;) {
#if JSON_TOOL_ENABLE_PARSE && JSON_TOOL_ENABLE_WRITE && LINE_TOOL_ENABLE
        receiver.Poll();
#endif
        if (heartbeat.hasTimedElapsed (500, true)) {
            if (context->watchdogTask != nullptr) xTaskNotifyGive (context->watchdogTask);
#if JSON_TOOL_ENABLE_PARSE && JSON_TOOL_ENABLE_WRITE && LINE_TOOL_ENABLE
            if (rejectedFrames != 0) {
                Serial::Str ("[esp8266] rejected_json=");
                Serial::Dec (rejectedFrames);
                Serial::Str ("\r\n");
                rejectedFrames = 0;
            }
#endif
        }
        vTaskDelayUntil (&wake, pdMS_TO_TICKS (5));
    }
}

}  // namespace Telemetry
