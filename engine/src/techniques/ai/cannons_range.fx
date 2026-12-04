// Marks on the sea drawn after it (SeaWaterMarks): not depth tested, since the heights the lines follow (WaveXZ) and
// the drawn water differ by up to a metre and its crests would cut them.
technique CannonsRange
{
    pass p0
    {
        ZEnable = false;
        ZWriteEnable = false;
        CullMode = none;
        Lighting = false;
        AlphaBlendEnable = true;
        AlphaTestEnable = false;

        SrcBlend = srcalpha;
        DestBlend = invsrcalpha;

        ColorOp[0] = selectarg1;
        ColorArg1[0] = diffuse;

        AlphaOp[0] = selectarg1;
        AlphaArg1[0] = diffuse;

        ColorOp[1] = disable;
    }
}

// The aiming camera's walls along its board's zone edges: standing in the scene, depth tested.
technique CannonAimWalls
{
    pass p0
    {
        ZWriteEnable = false;
        CullMode = none;
        Lighting = false;
        AlphaBlendEnable = true;
        AlphaTestEnable = false;

        SrcBlend = srcalpha;
        DestBlend = invsrcalpha;

        ColorOp[0] = selectarg1;
        ColorArg1[0] = diffuse;

        AlphaOp[0] = selectarg1;
        AlphaArg1[0] = diffuse;

        ColorOp[1] = disable;
    }
}
