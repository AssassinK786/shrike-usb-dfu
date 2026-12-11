// SPDX-License-Identifier: MIT OR Apache-2.0
// diag_in17 plus an input on GPIO6 (as uart_echo has): the open flow writes extra pad bits for it.
module diag_rx6 (input wire clk, input wire rx0, input wire rx1, output wire a18, output wire a4, output wire LED, output wire clk_en);
    assign clk_en = 1'b1;
    reg [6:0] d = 0; reg tick = 0; reg [3:0] t = 0;
    always @(posedge clk) begin
        tick <= 0;
        if (d == 7'd107) begin d <= 0; tick <= 1; end else d <= d + 1'b1;
        if (tick) t <= t + 1'b1;
    end
    assign a4 = t[0] ^ rx0; assign a18 = t[2] ^ rx1; assign LED = t[3];
endmodule
