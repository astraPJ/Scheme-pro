//
// Created by Albus on 2026/9/20.
//
#include "Exception.h"

namespace SchemeException
{
    /**
     * @brief The Basic Exception thrown by Reader.
     * @param msg
     * @param pos
     */
    Reader_Error::Reader_Error(const std::string& msg, std::optional<Position> pos):std::runtime_error(msg),position(pos){}

    /**
     * @brief Use only when the program performs an operation that is previously thought impossible.
     * @param msg the error message of the fatal error
     * @param pos for extension
     */
    Fatal_Error::Fatal_Error(const std::string& msg, std::optional<Position> pos)
        : std::runtime_error(msg), position(pos) {}
    /**
     * @brief Use only when the program enters an infinite loop.
     * @param msg the error message of the infinite loop
     * @param pos for extension
     */
    Infinite_Loop::Infinite_Loop(const std::string& msg, std::optional<Position> pos)
        : std::runtime_error(msg), position(pos) {}

    Analyzer_Error::Analyzer_Error(const std::string& msg, std::optional<Position> pos)
        : std::runtime_error(msg), position(pos) {}
}
