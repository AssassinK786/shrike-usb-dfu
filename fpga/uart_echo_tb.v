`timescale 1ns/1ps
module tb;
    reg clk = 0; always #10 clk = ~clk;       // 50 MHz
    reg rx0 = 1, rx1 = 1; wire tx0, tx1, LED, clk_en;
    uart_echo dut (.clk(clk), .rx0(rx0), .tx0(tx0), .rx1(rx1), .tx1(tx1), .LED(LED), .clk_en(clk_en));
    localparam BIT = 8680;                    // 115200 baud
    task automatic send(input [7:0] b, input ch); integer i; begin
        if (ch) rx1 = 0; else rx0 = 0; #BIT;
        for (i = 0; i < 8; i = i + 1) begin if (ch) rx1 = b[i]; else rx0 = b[i]; #BIT; end
        if (ch) rx1 = 1; else rx0 = 1; #BIT; end endtask
    reg [7:0] got0 [0:127]; reg [7:0] got1 [0:127]; integer n0 = 0, n1 = 0;
    task automatic mon(input ch); reg [7:0] v; integer i; begin
        if (ch) begin @(negedge tx1); #(BIT/2); end else begin @(negedge tx0); #(BIT/2); end
        for (i = 0; i < 8; i = i + 1) begin #BIT; v[i] = ch ? tx1 : tx0; end
        #BIT; if (ch ? !tx1 : !tx0) $display("framing error ch%0d", ch);
        if (ch) begin got1[n1] = v; n1 = n1 + 1; end else begin got0[n0] = v; n0 = n0 + 1; end end endtask
    integer k, ka, kb, errors = 0;
    initial begin #1000; fork
        begin for (ka = 0; ka < 100; ka = ka + 1) send(8'h41 + ka * 17, 0); end   // back-to-back
        begin for (kb = 0; kb < 100; kb = kb + 1) send(8'h30 + kb * 29, 1); end
        begin repeat (100) mon(0); end
        begin repeat (100) mon(1); end
    join
    for (k = 0; k < 100; k = k + 1) begin
        if (got0[k] !== ((8'h41 + k * 17) & 255)) begin errors = errors + 1; $display("ch0 %0d got %h", k, got0[k]); end
        if (got1[k] !== ((8'h30 + k * 29) & 255)) begin errors = errors + 1; $display("ch1 %0d got %h", k, got1[k]); end
    end
    if (errors) $display("ECHO SIM FAIL %0d", errors); else $display("ECHO SIM PASS (200 bytes, 2 channels, back-to-back)"); $finish; end
    initial begin #20000000 $display("TIMEOUT"); $finish; end
endmodule
