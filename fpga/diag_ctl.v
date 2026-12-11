// SPDX-License-Identifier: MIT OR Apache-2.0
// Control: a17/a18 as diag_out plus a4 (FPGA GPIO4 -> RP2040 GPIO1, known-good output) toggling,
// so edges on RP GPIO1 prove the design runs while GPIO14/15 are probed.
module diag_ctl (input wire clk, output wire a17, output wire a18, output wire a4, output wire LED, output wire clk_en);
    assign clk_en = 1'b1;
    reg [11:0] c = 0;
    always @(posedge clk) c <= c + 1'b1;
    assign a17 = c[8];
    assign a18 = c[10];
    assign a4  = c[9];
    assign LED = c[11];
endmodule
