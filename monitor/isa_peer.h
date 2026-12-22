/* Included by cpu1.c after the mailbox declarations. */
static volatile unsigned x, y, phase;
static int send(unsigned);
static int wait_for(volatile unsigned *, unsigned);
#define OP(s) __asm__ volatile(s ::: "memory")

static void worker(unsigned cmd)
{
    if (cmd == 1) {
        OP(".rept 128\nwfe\n.endr");
        result = FM1_FLASH_CORE();
    } else if (cmd <= 2001) {
        y = 1;
        if (cmd > 1001) SYNC();
        result = x;
    } else if (cmd == 2004) {
        OP("lockset\ncsync");
        phase = cmd;
        OP("csync\nlockset\ncsync");
        result = x;
        OP("csync\nlockclr");
    } else {
        phase = cmd;
        SYNC();
        if (cmd == 2003) OP("lockclr\ncsync");
        OP("lockset\ncsync");
        result = x;
        OP("csync\nlockclr");
    }
}

static void peer_tests(unsigned *out)
{
    for (unsigned i = 2; i < 11; i++) out[i] = 0;
    out[2] = FM1_FLASH_CORE();
    if (!send(1)) return;
    out[3] = result;
    for (unsigned cmd = 2; cmd <= 2001; cmd++) {
        x = y = 0;
        SYNC();
        request = cmd;
        x = 1;
        if (cmd > 1001) SYNC();
        unsigned seen = y;
        if (!wait_for(&done, cmd)) return;
        out[4 + (cmd > 1001)] += !seen && !result;
    }
#ifndef LAST_LOCK
#define LAST_LOCK 2003
#endif
    for (unsigned cmd = 2002; cmd <= LAST_LOCK; cmd++) {
        x = 1;
        if (cmd != 2004) OP("lockset\ncsync");
        request = cmd;
        SYNC();
        int started = wait_for(&phase, cmd);
        unsigned start = REG(0x10804);
        while (REG(0x10804) - start < 48000 && done != cmd) {}
        unsigned early = done == cmd;
        x = 0;
        OP("csync\nlockclr\ncsync");
        if (!started || !wait_for(&done, cmd)) return;
        out[cmd-1996] = 4 | (early << 1) | result;
    }
}
