#pragma once
#include <cstdint>
#include <deque>
#include <filesystem>

struct Visit {
    std::filesystem::path folder,selected;
    uintmax_t page=0;
    bool source=false;
};
enum class Travel { open,back,forward,refresh };

// Browsing is asynchronous. Looking at a destination never consumes it.
// Only commit a move once the worker has returned a successful listing.
class FolderTrail {
    std::deque<Visit> past,future;
    static void push(std::deque<Visit>& stack,const Visit& visit) {
        stack.push_back(visit);
        if (stack.size()>32) stack.pop_front();
    }
public:
    const Visit* target(Travel move) const {
        if (move==Travel::back && !past.empty()) return &past.back();
        if (move==Travel::forward && !future.empty()) return &future.back();
        return nullptr;
    }
    void commit(const Visit& previous,const std::filesystem::path& destination,Travel move) {
        if (previous.folder.empty() || move==Travel::refresh) return;
        if (move==Travel::open) {
            if (destination==previous.folder) return;
            push(past,previous);
            future.clear();
        } else if (auto visit=target(move);visit && visit->folder==destination) {
            bool back=move==Travel::back;
            push(back?future:past,previous);
            (back?past:future).pop_back();
        }
    }
};
