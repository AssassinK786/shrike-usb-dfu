// blink_ext: LED D12 (FPGA GPIO16) toggles every 2^23 clocks = 0.168 s (period 0.335 s, ~3 Hz),
// counted from the board's external 50 MHz oscillator X1 (EXT_OSC -> FPGA GPIO2).
// No internal oscillator, no clk_en / OSC enable port.
// Two 12-bit counters with a registered carry keep the logic shallow (timing at 50 MHz).
module blink_ext (
    input  wire clk,
    output wire LED
);
    reg [11:0] lo = 12'd0;
    reg [11:0] hi = 12'd0;
    reg        w  = 1'b0;

    always @(posedge clk) begin
        lo <= lo + 12'd1;
        w  <= (lo == 12'hFFE);   // pulses in the cycle after lo wraps
        if (w) hi <= hi + 12'd1;
    end

    assign LED = hi[11];
endmodule
