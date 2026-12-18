#pragma once

#include <cstdint>
#include <exception>
#include <iomanip>
#include <sstream>
#include <string>

#include "nanodb.hpp"

class CommandDispatcher {
    NanoDB& db_;

public:
    explicit CommandDispatcher(NanoDB& db) : db_(db) {}

    std::string dispatch(const std::string& command_line) {
        std::istringstream ss(command_line);
        std::string cmd;
        if (!(ss >> cmd)) {
            return "ERR empty command";
        }

        std::string extra;

        if (cmd == "insert") {
            int64_t ts = 0;
            double val = 0.0;
            if (!(ss >> ts >> val) || (ss >> extra)) {
                return "ERR usage: insert <timestamp> <value>";
            }
            try {
                db_.insert(ts, val);
                return "OK";
            } catch (const std::exception& e) {
                return std::string("ERR ") + e.what();
            }
        }

        if (cmd == "query") {
            int64_t start = 0;
            int64_t end = 0;
            if (!(ss >> start >> end) || (ss >> extra)) {
                return "ERR usage: query <start> <end>";
            }
            try {
                auto results = db_.query(start, end);
                std::ostringstream out;
                out << "RESULT " << results.size();
                out << std::setprecision(17);
                for (const auto& [ts, val] : results) {
                    out << '\n' << ts << ": " << val;
                }
                return out.str();
            } catch (const std::exception& e) {
                return std::string("ERR ") + e.what();
            }
        }

        if (cmd == "save") {
            std::string filename;
            if (!(ss >> filename) || (ss >> extra)) {
                return "ERR usage: save <filename>";
            }
            try {
                db_.save(filename);
                return "OK";
            } catch (const std::exception& e) {
                return std::string("ERR ") + e.what();
            }
        }

        if (cmd == "load") {
            std::string filename;
            if (!(ss >> filename) || (ss >> extra)) {
                return "ERR usage: load <filename>";
            }
            try {
                db_.load(filename);
                return "OK";
            } catch (const std::exception& e) {
                return std::string("ERR ") + e.what();
            }
        }

        if (cmd == "stats") {
            if (ss >> extra) {
                return "ERR usage: stats";
            }
            std::ostringstream out;
            out << "Blocks: " << db_.getBlockCount()
                << " Points: " << db_.getPointCount()
                << " CompressedBytes: " << db_.getCompressedBytes();
            return out.str();
        }

        if (cmd == "help") {
            return "Commands: insert <ts> <val> | query <start> <end> | save <file> | load <file> | stats | help | quit";
        }

        if (cmd == "quit" || cmd == "exit") {
            return "BYE";
        }

        return "ERR unknown command (type 'help')";
    }
};
