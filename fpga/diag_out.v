// SPDX-License-Identifier: MIT OR Apache-2.0
// a17 toggles fast, a18 toggles 16x slower: edge counts on RP2040 GPIO15/GPIO14 show which pads drive out.
module diag_out (input wire clk, output wire a17, output wire a18, output wire LED, output wire clk_en);
    assign clk_en = 1'b1;
    reg [11:0] c = 0;
    always @(posedge clk) c <= c + 1'b1;
    assign a17 = c[8];
    assign a18 = c[10];
    assign LED = c[11];
endmodule
