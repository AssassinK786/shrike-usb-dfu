// SPDX-License-Identifier: MIT OR Apache-2.0
// GPIO17/18 retest (NOTES_gpio18.md). GPIO18 plain output plus GPIO4 (known good) toggling identically as control.
// f3/f5 (FPGA GPIO3/GPIO5 -> RP GPIO2/GPIO3) are a fabric-running indicator, read by the firmware probe.
module gp18c (input wire clk, output wire a18, output wire a4, output wire f3, output wire f5, output wire LED, output wire clk_en);
    assign clk_en = 1'b1;
    reg [6:0] d = 0; reg tick = 0; reg [3:0] t = 0;
    always @(posedge clk) begin
        tick <= 0;
        if (d == 7'd107) begin d <= 0; tick <= 1; end else d <= d + 1'b1;
        if (tick) t <= t + 1'b1;
    end
    assign f3 = t[3]; assign f5 = t[1]; assign LED = t[3];
    assign a18 = t[2]; assign a4 = t[2];
endmodule
