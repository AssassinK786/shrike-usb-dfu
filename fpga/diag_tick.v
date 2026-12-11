// SPDX-License-Identifier: MIT OR Apache-2.0
// Like diag_ctl but with the uart_echo counter style: a compare-and-clear divider (tick every 108 clocks),
// a 4-bit counter enabled by the tick. a4 (GPIO4->RP GPIO1), a17 (->GPIO15), a18 (->GPIO14) toggle.
module diag_tick (input wire clk, output wire a17, output wire a18, output wire a4, output wire LED, output wire clk_en);
    assign clk_en = 1'b1;
    reg [6:0] d = 0; reg tick = 0; reg [3:0] t = 0;
    always @(posedge clk) begin
        tick <= 0;
        if (d == 7'd107) begin d <= 0; tick <= 1; end else d <= d + 1'b1;
        if (tick) t <= t + 1'b1;
    end
    assign a4 = t[0]; assign a17 = t[1]; assign a18 = t[2]; assign LED = t[3];
endmodule
