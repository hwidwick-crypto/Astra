#pragma once
// Bridge between kdmapper's Log( ... ) macro and the loader log.
//
// Upstream kdmapper discards every diagnostic message. The loader keeps the
// mapping process diagnosable, so vendor/kdmapper/include/utils.hpp expands
// Log(...) into a temporary Stream here and the finished line is forwarded to
// the loader's session log (file + Logs page).
#include <Windows.h>
#include <ios>
#include <ostream>
#include <sstream>
#include <string>

namespace astra::log_sink {
void WriteKernelLine(const std::string& line);

inline std::string Narrow(const wchar_t* text) {
    if (!text) return {};
    const int length = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (length <= 1) return {};
    std::string narrow(static_cast<size_t>(length - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, -1, narrow.data(), length, nullptr, nullptr);
    return narrow;
}

class Stream {
public:
    Stream() = default;
    Stream(const Stream&) = delete;
    Stream& operator=(const Stream&) = delete;
    ~Stream() {
        const std::string line = buffer_.str();
        if (!line.empty()) WriteKernelLine(line);
    }

    Stream& operator<<(const wchar_t* value) { buffer_ << Narrow(value); return *this; }
    Stream& operator<<(const std::wstring& value) { buffer_ << Narrow(value.c_str()); return *this; }
    Stream& operator<<(const char* value) {
        if (value) buffer_ << value;
        return *this;
    }
    Stream& operator<<(const std::string& value) { buffer_ << value; return *this; }
    Stream& operator<<(std::ostream& (*manipulator)(std::ostream&)) {
        manipulator(buffer_);
        return *this;
    }
    Stream& operator<<(std::ios_base& (*manipulator)(std::ios_base&)) {
        manipulator(buffer_);
        return *this;
    }
    template <typename T>
    Stream& operator<<(const T& value) {
        buffer_ << value;
        return *this;
    }

private:
    std::ostringstream buffer_;
};
} // namespace astra::log_sink

// Upstream kdmapper throws every diagnostic away. This copy forwards the lines
// to the loader log through astra::log_sink above.
#if defined(DISABLE_OUTPUT)
	#define Log(content)
#else
	#define Log(content) (::astra::log_sink::Stream() << content)
#endif