// SPDX-License-Identifier: MIT OR Apache-2.0
// diag_only18 plus an input on GPIO17 (as uart_echo has) mixed into a18: does an input pad next door
// change whether GPIO18 drives?
module diag_in17 (input wire clk, input wire rx1, output wire a18, output wire a4, output wire LED, output wire clk_en);
    assign clk_en = 1'b1;
    reg [6:0] d = 0; reg tick = 0; reg [3:0] t = 0;
    always @(posedge clk) begin
        tick <= 0;
        if (d == 7'd107) begin d <= 0; tick <= 1; end else d <= d + 1'b1;
        if (tick) t <= t + 1'b1;
    end
    assign a4 = t[0]; assign a18 = t[2] ^ rx1; assign LED = t[3];
endmodule
