#pragma once

#include <linux/input.h>
#include <tuple>

namespace keypass::host
{
// A stream needs a lookahead or proof it is drained before another stream can
// advance. A budget yield leaves existing lookaheads intact for the next poll.
template <typename Streams, typename Fill>
auto nextInput(Streams &streams, Fill fill) -> typename Streams::value_type *
{
    typename Streams::value_type *candidate = nullptr;
    const auto time = [](const input_event &event)
    { return std::tie(event.input_event_sec, event.input_event_usec); };
    for (auto &stream : streams)
    {
        if (!stream.next && !fill(stream))
        {
            return nullptr;
        }
        if (stream.next &&
            (!candidate || time(*stream.next) < time(*candidate->next)))
        {
            candidate = &stream;
        }
    }
    return candidate;
}
} // namespace keypass::host
