#include "net/RtcStreamWindow.hpp"
#include <cassert>
#include <limits>

int main()
{
    using lcenet::RtcStreamWindow;
    RtcStreamWindow sender, receiver;
    assert(sender.SendBudget() == 0);
    assert(!sender.AcceptCredit(0));
    assert(!sender.AcceptCredit(std::numeric_limits<size_t>::max()));
    assert(receiver.Granted(RtcStreamWindow::Capacity));
    assert(sender.AcceptCredit(RtcStreamWindow::Capacity));
    assert(!sender.AcceptCredit(1));
    // A stalled consumer must stop the sender after exactly one window.
    for (int i = 0; i < RtcStreamWindow::Capacity / RtcStreamWindow::Chunk; ++i)
    {
        assert(sender.Sent(RtcStreamWindow::Chunk));
        assert(receiver.Received(RtcStreamWindow::Chunk));
        assert(receiver.GrantBudget() == 0);
    }
    assert(!sender.Sent(1));
    assert(!receiver.Received(1));
    assert(!receiver.Consumed(RtcStreamWindow::Capacity + 1));
    assert(receiver.Consumed(97));
    assert(receiver.GrantBudget() == 97);
    assert(receiver.Granted(97));
    assert(sender.AcceptCredit(97));
    assert(!sender.Sent(98));
    assert(sender.Sent(97));
    assert(receiver.Received(97));
    // Half-close preserves queued bytes but never grants more receive credit.
    sender.LocalFin();
    receiver.RemoteFin();
    assert(sender.SendBudget() == 0);
    assert(receiver.GrantBudget() == 0);
    assert(!receiver.ReceiveDrained());
    assert(!receiver.Received(1));
    assert(receiver.Consumed(RtcStreamWindow::Capacity));
    assert(receiver.ReceiveDrained());
    RtcStreamWindow oversized;
    assert(oversized.Granted(RtcStreamWindow::Capacity));
    assert(!oversized.Received(RtcStreamWindow::Chunk + 1));
}
