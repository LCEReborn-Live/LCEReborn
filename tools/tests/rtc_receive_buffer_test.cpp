#include "net/RtcReceiveBuffer.hpp"
#include <cassert>
#include <cstdio>
#include <vector>

int main()
{
    lcenet::RtcReceiveBuffer buffer;
    std::vector<unsigned char> input(16384), output(7919);
    for (size_t i = 0; i < input.size(); ++i)
        input[i] = static_cast<unsigned char>(i);
    assert(!buffer.Receive(input.data(), 1));
    assert(buffer.Granted(buffer.GrantBudget()));
    size_t sent = 0, received = 0;
    // Fill completely, then use unequal producer/consumer sizes for repeated wraps.
    for (int i = 0; i < 16; ++i)
    {
        assert(buffer.Receive(input.data(), input.size()));
        sent += input.size();
    }
    assert(!buffer.Receive(input.data(), 1));
    for (int i = 0; i < 2000; ++i)
    {
        const size_t count = buffer.Read(output.data(), output.size());
        for (size_t j = 0; j < count; ++j)
            assert(output[j] == static_cast<unsigned char>(received + j));
        received += count;
        if (buffer.GrantBudget() >= input.size())
        {
            assert(buffer.Granted(input.size()));
            assert(buffer.Receive(input.data(), input.size()));
            sent += input.size();
        }
    }
    buffer.RemoteFin();
    assert(!buffer.Eof());
    assert(buffer.GrantBudget() == 0);
    assert(!buffer.Receive(input.data(), 1));
    while (buffer.Pending())
    {
        const size_t count = buffer.Read(output.data(), output.size());
        for (size_t j = 0; j < count; ++j)
            assert(output[j] == static_cast<unsigned char>(received + j));
        received += count;
    }
    assert(received == sent);
    assert(buffer.Eof());
    assert(buffer.Read(output.data(), output.size()) == 0);
    std::printf("RTC receive buffer: %zu bytes preserved across wraps and FIN\n", received);
}
