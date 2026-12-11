// SPDX-License-Identifier: MIT OR Apache-2.0
// tx1 = 0x55-style square wave at 115200 baud bit rate (CDC1 should receive garbage bytes);
// tx0 = rx1 passthrough (bytes written to CDC1 appear on CDC0).
module diag_ports (input wire clk, input wire rx1, output wire tx1, output wire tx0, output wire LED, output wire clk_en);
    assign clk_en = 1'b1;
    reg [8:0] c = 0; reg sq = 0;
    always @(posedge clk) if (c == 9'd433) begin c <= 0; sq <= ~sq; end else c <= c + 1'b1;
    assign tx1 = sq;
    assign tx0 = rx1;
    assign LED = sq;
endmodule
