#include <string>
#include <string_view>
#include <format>
#include <iostream>

enum class LogLevel {
    Info,
    Debug,
    Warn,
    Error,
};


class Env {
public:
    static Env& Instance() {
        static Env instance;
        return instance;
    }

    template<typename... Args>
    static void PutLog(LogLevel level, const std::string_view message, Args... format_items) {
        std::string str = std::vformat(message, std::make_format_args(format_items...));
        EmitLog(level, str);

    }

private:
    Env() = default;
    static void EmitLog(LogLevel level, const std::string& message) {
        // Implementation to emit log messages
        std::cout << "[" << static_cast<int>(level) << "] " << message << std::endl;
    };
};