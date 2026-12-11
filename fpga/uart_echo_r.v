// SPDX-License-Identifier: MIT OR Apache-2.0
// CDC1 reroute test (FPGA GPIO3 -> RP GPIO2 carries tx1; GPIO5 = counter, fabric-running indicator).
// Two independent 115200 8N1 UART echoes (50 MHz on-chip oscillator).
// One shared 4x-baud tick (50 MHz / 108 = 463 kHz, baud 115741, +0.5 %); a one-byte holding register per channel.
// LED toggles on every echoed byte. Kept small: the router fails on larger counter-heavy versions.
module uart_chan (
    input  wire clk, input wire tick, input wire rx, output reg tx, output reg got
);
    reg r1 = 1, r2 = 1;
    always @(posedge clk) begin r1 <= rx; r2 <= r1; end
    // receiver: sampled in the middle of each bit (phase 2 of 4)
    reg rbusy = 0; reg [1:0] rp = 0; reg [3:0] rb = 0; reg [7:0] rs = 0;
    reg [7:0] hold = 0; reg hvalid = 0;
    // transmitter
    reg tbusy = 0; reg [1:0] tp = 0; reg [3:0] tb = 0; reg [8:0] ts = 9'h1FF;
    initial begin tx = 1; got = 0; end
    always @(posedge clk) begin
        got <= 0;
        if (tick) begin
            // --- RX ---
            if (!rbusy) begin
                if (!r2) begin rbusy <= 1; rp <= 0; rb <= 0; end
            end else begin
                rp <= rp + 1'b1;
                if (rp == 2) begin
                    if (rb == 0) begin if (r2) rbusy <= 0; end      // false start
                    else if (rb != 9) rs <= {r2, rs[7:1]};          // data bits, LSB first
                    else begin                                       // stop bit
                        rbusy <= 0;
                        if (r2 && !hvalid) begin hold <= rs; hvalid <= 1; end
                    end
                    rb <= rb + 1'b1;
                end
            end
            // --- TX ---
            if (!tbusy) begin
                tx <= 1;
                if (hvalid) begin ts <= {1'b1, hold}; tbusy <= 1; tp <= 0; tb <= 0; hvalid <= 0; tx <= 0; got <= 1; end
            end else begin
                tp <= tp + 1'b1;
                if (tp == 3) begin
                    tb <= tb + 1'b1;
                    if (tb == 9) begin
                        if (hvalid) begin ts <= {1'b1, hold}; tb <= 0; tx <= 0; hvalid <= 0; got <= 1; end  // back-to-back
                        else begin tbusy <= 0; tx <= 1; end
                    end else begin tx <= ts[0]; ts <= {1'b1, ts[8:1]}; end
                end
            end
        end
    end
endmodule

module uart_echo_r (
    input  wire clk, input wire rx0, output wire tx0, input wire rx1, output wire tx1,
    output wire LED, output wire clk_en, output wire f5
);
    assign clk_en = 1'b1;
    reg [6:0] c = 0; reg tick = 0;
    always @(posedge clk) begin
        tick <= (c == 7'd107);
        c <= (c == 7'd107) ? 7'd0 : c + 1'b1;
    end
    reg [3:0] ft = 0; always @(posedge clk) if (tick) ft <= ft + 1'b1;
    assign f5 = ft[1];
    wire g0, g1; reg led = 0;
    uart_chan c0 (.clk(clk), .tick(tick), .rx(rx0), .tx(tx0), .got(g0));
    uart_chan c1 (.clk(clk), .tick(tick), .rx(rx1), .tx(tx1), .got(g1));
    always @(posedge clk) if (g0 | g1) led <= ~led;
    assign LED = led;
endmodule
