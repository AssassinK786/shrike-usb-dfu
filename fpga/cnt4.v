// SPDX-License-Identifier: MIT OR Apache-2.0
// Start-rate probe, open flow: free-running 4-bit counter on the MCU bus pads, like the vendor counter_4bit example
// (count[0..3] on FPGA GPIO3,4,5,6 -> RP GPIO2,1,3,0). Bit 0 toggles every 2^22 clocks (84 ms).
module cnt4 (input wire clk, output wire c0, output wire c1, output wire c2, output wire c3, output wire LED, output wire clk_en);
    assign clk_en = 1'b1;
    reg [25:0] n = 0;
    always @(posedge clk) n <= n + 1'b1;
    assign c0 = n[22]; assign c1 = n[23]; assign c2 = n[24]; assign c3 = n[25];
    assign LED = n[25];
endmodule
