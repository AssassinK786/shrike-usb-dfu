// SPDX-License-Identifier: MIT OR Apache-2.0
// Input-direction test of the GPIO17/18 nets: FPGA GPIO17 and GPIO18 are inputs, registered and echoed on
// GPIO5 (<- GPIO17) and GPIO3 (<- GPIO18), which are known-good outputs (RP GPIO3 / RP GPIO2).
module gin (input wire clk, input wire in17, input wire in18, output wire f3, output wire f5, output wire a4, output wire LED, output wire clk_en);
    assign clk_en = 1'b1;
    reg [1:0] s17 = 0, s18 = 0;
    always @(posedge clk) begin s17 <= {s17[0], in17}; s18 <= {s18[0], in18}; end
    assign f5 = s17[1]; assign f3 = s18[1]; assign a4 = s17[1] ^ s18[1]; assign LED = s17[1];
endmodule
