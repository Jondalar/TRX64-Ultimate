-- SPDX-License-Identifier: GPL-3.0-or-later
-- T56 (from TRX64U-MultiCore's trx64-mc/c128 cores/c128/sim/tb_drive1571.vhd, T170 D8 S6): drive A's mm_drive (designs/c64_basic/mm_drive/) as a 1571. A test program (rom1571.hex, made by mk_rom1571.py; NOT a drive ROM) runs on the
-- drive's own 6502 and the bench watches what the gateware does with it:
--   1. the drive type register takes a 1 and reads it back (the drive library's probe, can_1571; the 1541 before T56 had no such register),
--   2. VIA 1 port A bit 2 is the side: the side register follows it,
--   3. VIA 1 port A bit 5 is the 2 MHz mode: the same delay loop takes half the time,
--   4. the CIA's serial register sends a byte: eight CNT rising edges on fast_clk_o (SRQ) with the byte on data_o (DATA), MSB first,
--   5. the CIA receives a byte: eight edges on fast_clk_i with the bits on data_i land in the serial register,
--   6. the CPU's debug stream marks the opcode fetches in bit 31 (drv_dbg.v's step and breakpoint), and only those.
-- The memory behind the drive (64 KB image: RAM below, the program as ROM at +0x8000) is a model with the DDR2 handshake of mem_bus_pkg.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use std.textio.all;

library work;
use work.io_bus_pkg.all;
use work.mem_bus_pkg.all;

entity tb_drive1571 is
end entity;

architecture sim of tb_drive1571 is
    constant c_base  : natural := 16#10000#;           -- g_ram_base: the image starts here
    signal clock     : std_logic := '0';
    signal reset     : std_logic := '1';
    signal tick16, tick4, tick1k : std_logic := '0';
    signal io_req    : t_io_req := c_io_req_init;
    signal io_resp   : t_io_resp;
    signal mem_req   : t_mem_req_32;
    signal mem_resp  : t_mem_resp_32 := c_mem_resp_32_init;
    signal atn_i     : std_logic := '1';
    signal clk_i     : std_logic := '1';
    signal data_i    : std_logic := '1';
    signal fclk_i    : std_logic := '1';
    signal atn_o, clk_o, data_o, fclk_o : std_logic;
    signal marker    : integer := -1;
    signal rx_byte   : std_logic_vector(7 downto 0) := (others => '0');
    signal tx_byte   : std_logic_vector(7 downto 0) := (others => '0');
    signal tx_edges  : integer := 0;
    signal fails     : integer := 0;
    signal dbg       : std_logic_vector(31 downto 0);
    signal dbg_valid : std_logic;
    signal ib_op_hi, ib_arg, ib_arg_hi : integer := 0;   -- reads of $8002 (LDA #) with bit 31, of $8003 (its operand), and of those with bit 31
    signal done      : boolean := false;
    type t_times is array (0 to 15) of time;
    signal mtime     : t_times := (others => 0 ns);
    function hexv(c : character) return natural is
    begin
        if c >= '0' and c <= '9' then return character'pos(c) - character'pos('0'); end if;
        return character'pos(c) - character'pos('A') + 10;
    end function;
begin
    clock <= not clock after 5 ns when not done else clock;       -- 100 MHz

    -- the drive's timing ticks (clock 100 MHz: 4 MHz = every 25th, 16 MHz about every 6th)
    process(clock)
        variable c4 : natural := 0;
        variable c16 : natural := 0;
        variable c1k : natural := 0;
    begin
        if rising_edge(clock) then
            tick4 <= '0'; tick16 <= '0'; tick1k <= '0';
            c4 := c4 + 1; c16 := c16 + 1; c1k := c1k + 1;
            if c4 = 25 then c4 := 0; tick4 <= '1'; end if;
            if c16 = 6 then c16 := 0; tick16 <= '1'; end if;
            if c1k = 100000 then c1k := 0; tick1k <= '1'; end if;
        end if;
    end process;

    dut: entity work.mm_drive
    generic map (
        g_big_endian => false, g_audio => false,
        g_cpu_tag => X"04", g_floppy_tag => X"02", g_disk_tag => X"03", g_audio_tag => X"01",
        g_audio_base => X"0000000", g_ram_base => to_unsigned(c_base, 28) )
    port map (
        clock => clock, reset => reset, drive_stop => '0',
        tick_16MHz => tick16, tick_4MHz => tick4, tick_1kHz => tick1k,
        io_req => io_req, io_resp => io_resp, io_irq => open,
        mem_req => mem_req, mem_resp => mem_resp,
        atn_o => atn_o, atn_i => atn_i, clk_o => clk_o, clk_i => clk_i,
        data_o => data_o, data_i => data_i, fast_clk_o => fclk_o, fast_clk_i => fclk_i,
        via1_port_a_o => open, via1_port_a_i => X"FF", via1_port_a_t => open,
        via1_ca2_o => open, via1_ca2_i => '1', via1_ca2_t => open,
        via1_cb1_o => open, via1_cb1_i => '1', via1_cb1_t => open,
        debug_data => dbg, debug_valid => dbg_valid,
        act_led_n => open, motor_led_n => open, dirty_led_n => open, audio_sample => open );

    process(clock)
    begin
        if rising_edge(clock) and dbg_valid = '1' and dbg(24) = '1' then
            if dbg(15 downto 0) = X"8002" and dbg(31) = '1' then ib_op_hi <= ib_op_hi + 1; end if;
            if dbg(15 downto 0) = X"8003" then ib_arg <= ib_arg + 1; end if;
            if dbg(15 downto 0) = X"8003" and dbg(31) = '1' then ib_arg_hi <= ib_arg_hi + 1; end if;
        end if;
    end process;

    -- the memory: the DDR2 handshake (request until rack, read data with dack_tag two clocks later), the program as the ROM, RAM writes of the CPU watched
    mem: process(clock)
        type t_mem is array (0 to 65535) of std_logic_vector(7 downto 0);
        variable m      : t_mem := (others => X"00");
        variable loaded : boolean := false;
        variable busy   : boolean := false;
        variable stag   : std_logic_vector(7 downto 0) := X"00";
        variable pend   : natural := 0;
        variable ptag   : std_logic_vector(7 downto 0);
        variable pdata  : std_logic_vector(31 downto 0);
        variable idx    : integer;
        file f          : text;
        variable l      : line;
        variable v      : std_logic_vector(7 downto 0);
        variable ch     : character;
        variable hi     : natural;
        variable ok     : boolean;
        variable a      : natural;
        variable fs     : file_open_status;
        variable mk     : integer := -1;
    begin
        if not loaded then
            loaded := true;
            file_open(fs, f, "rom1571.hex", read_mode);
            a := 16#8000#;
            while not endfile(f) loop
                readline(f, l);
                read(l, ch); hi := hexv(ch);
                read(l, ch);
                m(a) := std_logic_vector(to_unsigned(hi * 16 + hexv(ch), 8));
                a := a + 1;
            end loop;
            file_close(f);
        end if;
        if rising_edge(clock) then
            mem_resp.rack <= '0';
            mem_resp.dack_tag <= X"00";
            if pend > 0 then
                pend := pend - 1;
                if pend = 0 then
                    mem_resp.data <= pdata;
                    mem_resp.dack_tag <= ptag;
                end if;
            end if;
            if mem_req.request = '0' or (busy and mem_req.tag /= stag) then        -- back to back requests of two masters leave no gap
                busy := false;
            elsif not busy then
                busy := true;
                stag := mem_req.tag;
                mem_resp.rack <= '1';
                mem_resp.rack_tag <= mem_req.tag;
                idx := to_integer(mem_req.address) - c_base;
                -- mem_to_mem32 (route_through, as mm_drive uses it): a byte address, the byte in lane 0
                if idx >= 0 and idx < 65536 then
                    if mem_req.read_writen = '0' then
                        m(idx) := mem_req.data(7 downto 0);
                        if mem_req.tag = X"04" and idx = 16#10# then
                            mk := to_integer(unsigned(mem_req.data(7 downto 0)));
                            marker <= mk;
                            mtime(mk) <= now;
                        end if;
                        if mem_req.tag = X"04" and idx = 16#20# then
                            rx_byte <= mem_req.data(7 downto 0);
                        end if;
                    else
                        pdata := X"000000" & m(idx);
                        ptag := mem_req.tag;
                        pend := 2;
                    end if;
                elsif mem_req.read_writen = '1' then
                    pdata := X"00000000"; ptag := mem_req.tag; pend := 2;
                end if;
            end if;
        end if;
    end process;

    -- the burst out: every rising edge of fast_clk_o (SRQ) takes the level of data_o (DATA) into the shift register, MSB first. Only while the program sends (marker 3 .. 4).
    process(fclk_o)
    begin
        if rising_edge(fclk_o) and marker = 3 then
            tx_byte <= tx_byte(6 downto 0) & data_o;
            tx_edges <= tx_edges + 1;
        end if;
    end process;

    main: process
        variable d : std_logic_vector(7 downto 0);
        variable t01, t12 : time;
        variable ratio : real;

        procedure chk(name : string; ok : boolean) is
        begin
            if ok then
                report "ok   " & name;
            else
                report "FAIL " & name severity error;
                fails <= fails + 1;
            end if;
        end procedure;

        procedure io_wr(addr : natural; data : natural) is
        begin
            wait until rising_edge(clock);
            io_req.address <= to_unsigned(addr, 24);
            io_req.data <= std_logic_vector(to_unsigned(data, 8));
            io_req.write <= '1';
            wait until rising_edge(clock);
            io_req.write <= '0';
            for i in 0 to 20 loop wait until rising_edge(clock); end loop;
        end procedure;

        procedure io_rd(addr : natural; variable data : out std_logic_vector(7 downto 0)) is
            variable n : natural := 0;
        begin
            wait until rising_edge(clock);
            io_req.address <= to_unsigned(addr, 24);
            io_req.read <= '1';
            wait until rising_edge(clock);
            io_req.read <= '0';
            data := X"EE";
            while n < 30 loop
                wait until rising_edge(clock);
                if io_resp.ack = '1' then data := io_resp.data; exit; end if;
                n := n + 1;
            end loop;
        end procedure;

        procedure wait_marker(n : integer) is
            variable guard : natural := 0;
        begin
            while marker /= n and guard < 30000 loop      -- 3 ms of simulated time at most
                wait for 100 ns;
                guard := guard + 1;
            end loop;
            if marker /= n then report "FAIL marker " & integer'image(n) & " never came" severity error; fails <= fails + 1; end if;
            wait for 200 ns;
        end procedure;
    begin
        for i in 0 to 20 loop wait until rising_edge(clock); end loop;
        reset <= '0';
        for i in 0 to 20 loop wait until rising_edge(clock); end loop;

        -- 1. the drive type register: a 1 (1571) is taken and read back (the drive library's probe; the 1541 before T56 had no such register)
        io_wr(13, 1);
        io_rd(13, d);
        chk("drive type register: write 1, read 1 (1571)", d(1 downto 0) = "01");
        io_wr(13, 2);
        io_rd(13, d);
        chk("drive type register: write 2, read 2 (1581 as before)", d(1 downto 0) = "10");
        io_wr(13, 0);
        io_rd(13, d);
        chk("drive type register: write 0, read 0 (1541 as before)", d(1 downto 0) = "00");
        io_wr(13, 1);
        io_wr(2, 0);                                -- device number 8
        io_wr(0, 1);                                -- power on
        io_wr(1, 1);                                -- drive reset on ...
        io_wr(1, 0);                                -- ... and off: the program starts

        wait_marker(0);
        wait_marker(1);
        io_rd(6, d);
        chk("PA2 = 1: the side register reads side 1", d(0) = '1');
        wait_marker(2);
        io_rd(6, d);
        chk("PA2 = 1, PA5 = 1: still side 1", d(0) = '1');
        wait_marker(3);
        io_rd(6, d);
        chk("PA2 = 0: the side register reads side 0", d(0) = '0');

        t01 := mtime(1) - mtime(0);
        t12 := mtime(2) - mtime(1);
        ratio := real(t01 / 1 ns) / real(t12 / 1 ns);
        report "delay loop: " & time'image(t01) & " at 1 MHz, " & time'image(t12) & " with PA5 (2 MHz)";
        chk("PA5 = 1: the same loop takes half the time (ratio 1.8 .. 2.2)", ratio > 1.8 and ratio < 2.2);

        -- 4. the burst out: marker 3 is the start of the program's send, marker 4 its end
        wait_marker(4);
        chk("burst out: eight CNT rising edges on SRQ", tx_edges = 8);
        chk("burst out: the byte on DATA is 0xA5, MSB first", tx_byte = X"A5");
        chk("burst out: SRQ and DATA released again", fclk_o = '1' and data_o = '1');

        -- 5. the burst in: eight edges of the bus's SRQ with the bits of 0x5A on DATA
        wait_marker(5);
        for i in 7 downto 0 loop
            if i = 1 or i = 3 or i = 4 or i = 6 then data_i <= '1'; else data_i <= '0'; end if;   -- 0x5A = 0101 1010
            wait for 20 us;
            fclk_i <= '0';
            wait for 10 us;
            fclk_i <= '1';
            wait for 20 us;
        end loop;
        data_i <= '1';
        wait_marker(6);
        chk("burst in: the CIA's serial register holds 0x5A (stored by the program)", rx_byte = X"5A");

        chk("debug stream: bit 31 at the opcode fetch at $8002, once", ib_op_hi = 1);
        chk("debug stream: no bit 31 at the operand at $8003", ib_arg > 0 and ib_arg_hi = 0);
        wait for 0 ns;
        if fails = 0 then
            report "PASS tb_drive1571";
        else
            report "FAILED tb_drive1571: " & integer'image(fails) severity error;
        end if;
        done <= true;
        wait;
    end process;
end architecture;
