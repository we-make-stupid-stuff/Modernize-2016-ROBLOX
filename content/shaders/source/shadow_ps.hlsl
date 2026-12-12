// Vera CLAIM #113 shadow depth PS fixture: depth-only pass (D32 attachment, no color target).
// Old ShadowPS wrote float4(depth,1,0,0) (shadow.hlsl:46-50); v1 hardware depth replaces that store,
// so this PS is deliberately empty (depth is written by the rasterizer depth test, bias -1).
void main() {
}
