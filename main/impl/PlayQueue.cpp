#include "PlayQueue.h"

#include <algorithm>
#include <utility>

void PlayQueue::Mix(size_t first) {
    std::swap(order[0], order[first]);
    for (size_t i = order.size() - 1; i > 1; i--) {
        std::swap(order[i], order[1 + random() % i]);
    }
    current = 0;
}

void PlayQueue::Set(const Songs& songs, size_t start, bool shuffle) {
    list = songs;
    order = songs;
    shuffled = shuffle;
    current = 0;
    if (order.empty()) {
        return;
    }
    if (shuffle) {
        Mix(start < order.size() ? start : random() % order.size());
    } else if (start < order.size()) {
        current = start;
    }
}

void PlayQueue::SetShuffle(bool shuffle) {
    if (shuffle == shuffled) {
        return;
    }
    shuffled = shuffle;
    if (order.empty()) {
        return;
    }
    if (shuffle) {
        Mix(current);
    } else {
        const uint32_t song = order[current];
        order = list;
        current = std::find(order.begin(), order.end(), song) - order.begin();
    }
}

void PlayQueue::PlayNext(uint32_t song) {
    if (order.empty()) {
        list = {song};
        order = list;
        current = 0;
        return;
    }
    if (shuffled) {
        const auto later = std::find(order.begin() + current + 1, order.end(), song);
        if (later != order.end()) {
            order.erase(later);
            order.insert(order.begin() + current + 1, song);
            return;
        }
    }
    // In the list too, so that it stays when shuffle is turned off
    const auto here = std::find(list.begin(), list.end(), order[current]);
    list.insert(here == list.end() ? here : here + 1, song);
    order.insert(order.begin() + current + 1, song);
}

bool PlayQueue::Next(RepeatMode repeat) {
    if (order.empty()) {
        return false;
    }
    if (current + 1 < order.size()) {
        current++;
        return true;
    }
    current = 0;
    if (repeat != REPEAT_OFF) {
        return true;
    }
    if (shuffled) {
        Mix(random() % order.size());
    }
    return false;
}

bool PlayQueue::Previous(RepeatMode repeat) {
    if (order.empty() || (current == 0 && repeat == REPEAT_OFF)) {
        return false;
    }
    current = current == 0 ? order.size() - 1 : current - 1;
    return true;
}
