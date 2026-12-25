// BRAM warm-reload check. The open flow cannot put init data into the bitstream (brams.txt: "init none"),
// so the design fills the BRAM itself (addr^0x5A to all 512 words in the first 512 clocks after configuration)
// and then reads it back forever. LED blinks slowly (toggle every 0.67 s) only if the read-back returns the pattern; steady off if BRAM reads 0.
module bram_chk (
    input  wire clk,
    output wire LED,
    output wire clk_en
);
    assign clk_en = 1'b1;
    reg [7:0] mem [0:511];
    reg [25:0] cnt = 0;
    reg        filled = 0;
    reg [8:0]  wa = 0;
    reg [7:0]  q = 0;
    reg [7:0]  ra_d = 0;
    always @(posedge clk) begin
        cnt <= cnt + 1'b1;
        if (!filled) begin
            mem[wa] <= wa[7:0] ^ 8'h5A;
            wa <= wa + 1'b1;
            if (wa == 9'd511) filled <= 1'b1;
        end
        q <= mem[cnt[22:14]];
        ra_d <= cnt[21:14];
    end
    assign LED = filled & cnt[25] & (q == (ra_d ^ 8'h5A));
endmodule
