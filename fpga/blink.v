// Blink: the Shrike Lite's LED toggles once a second, from the 50 MHz on-chip
// oscillator.
//
// clk_en drives the oscillator's enable (pad 0 25): held at 1, or the
// oscillator does not run. An output pad's own enable needs no port: the
// flow holds it.
module blink (
    input  wire clk,
    output wire LED,
    output wire clk_en
);
    reg [31:0] counter = 32'd0;
    reg        led_status = 1'b0;

    assign clk_en = 1'b1;

    always @(posedge clk) begin
        counter <= counter + 32'd1;
        if (counter == 32'd50_000_000) begin
            led_status <= ~led_status;
            counter    <= 32'd0;
        end
    end

    assign LED = led_status;
endmodule
