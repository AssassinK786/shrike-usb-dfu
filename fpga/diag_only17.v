// SPDX-License-Identifier: MIT OR Apache-2.0
// diag_tick with only a4 (GPIO4) and a17 (GPIO17) as outputs, to see whether two adjacent top-edge outputs interfere.
module diag_only17 (input wire clk, output wire a17, output wire a4, output wire LED, output wire clk_en);
    assign clk_en = 1'b1;
    reg [6:0] d = 0; reg tick = 0; reg [3:0] t = 0;
    always @(posedge clk) begin
        tick <= 0;
        if (d == 7'd107) begin d <= 0; tick <= 1; end else d <= d + 1'b1;
        if (tick) t <= t + 1'b1;
    end
    assign a4 = t[0]; assign a17 = t[2]; assign LED = t[3];
endmodule
