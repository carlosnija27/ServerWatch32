#include "EventQueue.h"

bool EventQueue::begin(size_t capacity) {
    queue_ = xQueueCreate(capacity, sizeof(Event));
    capacity_ = queue_ ? capacity : 0;
    return queue_ != nullptr;
}

bool EventQueue::push(const Event& event, TickType_t wait) {
    if (!queue_) return false;
    if (xQueueSend(queue_, &event, wait) != pdTRUE) {
        dropped_ = dropped_ + 1;
        return false;
    }
    return true;
}

bool EventQueue::pop(Event& event, TickType_t wait) {
    if (!queue_) return false;
    return xQueueReceive(queue_, &event, wait) == pdTRUE;
}

size_t EventQueue::size() const {
    return queue_ ? uxQueueMessagesWaiting(queue_) : 0;
}
