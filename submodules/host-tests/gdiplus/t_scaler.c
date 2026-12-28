/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     GDI+ scales pictures with the filters of Windows, or with cheaper ones where the CPU has no SSE2
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdlib.h>

static int Allocations, Blocks, FailAt;

static void *TestMalloc(size_t Size)
{
    void *Block;

    if (++Allocations == FailAt)
        return NULL;
    Block = malloc(Size);
    if (Block)
        ++Blocks;
    return Block;
}

static void TestFree(void *Block)
{
    if (Block)
        --Blocks;
    free(Block);
}

#define malloc TestMalloc
#define free TestFree
#include "dll/win32/gdiplus/scaler.c"
#undef malloc
#undef free
#include <hostcheck.h>

#define ARRAY(a) ((int)(sizeof(a) / sizeof((a)[0])))
#define HOST_CHECK_EQUAL(a, b) HOST_CHECK_MSG((a) == (b), "%lld, not %lld", (long long)(a), (long long)(b))
#define GREY(v) (0xFF000000u | (ARGB)(v) * 0x010101u)

typedef struct
{
    const ARGB *Source;
    int Width, Height;
    ARGB *Target;
    int TargetWidth, TargetHeight;
    int NextRow, NextTarget, Reads, Writes;
    GpStatus ReadStatus, WriteStatus;
} PICTURE;

typedef struct
{
    int Width, Height, TargetWidth, TargetHeight;
} SIZES;

static const int Impulse = 11;

static int BandRows(int Width)
{
    return max(SCALE_BAND_ROWS, SCALE_BAND_PIXELS / Width);
}

static GpStatus Read(void *Context, INT X, INT Y, INT Width, INT Rows, ARGB *Pixels)
{
    PICTURE *Picture = Context;
    int Row;

    HOST_CHECK(Width >= 1 && Rows >= 1 && Rows <= BandRows(Width));
    HOST_CHECK(X >= 0 && X + Width <= Picture->Width);
    HOST_CHECK(Y >= Picture->NextRow && Y + Rows <= Picture->Height);
    Picture->NextRow = Y + Rows;
    ++Picture->Reads;
    if (Picture->ReadStatus != Ok)
        return Picture->ReadStatus;
    for (Row = 0; Row < Rows; ++Row)
        memcpy(Pixels + Row * Width, Picture->Source + (Y + Row) * Picture->Width + X, Width * sizeof(ARGB));
    return Ok;
}

static GpStatus Write(void *Context, INT FirstRow, INT Rows, const ARGB *Pixels, INT Stride)
{
    PICTURE *Picture = Context;
    int Row;

    HOST_CHECK(Rows >= 1 && Rows <= BandRows(Picture->TargetWidth) && FirstRow == Picture->NextTarget);
    HOST_CHECK(FirstRow + Rows <= Picture->TargetHeight);
    Picture->NextTarget += Rows;
    ++Picture->Writes;
    if (Picture->WriteStatus != Ok)
        return Picture->WriteStatus;
    for (Row = 0; Row < Rows; ++Row)
        memcpy(Picture->Target + (FirstRow + Row) * Picture->TargetWidth, (const BYTE *)Pixels + Row * Stride,
               Picture->TargetWidth * sizeof(ARGB));
    return Ok;
}

static struct scale_request Request(const SIZES *Size, InterpolationMode Mode, BOOL Half, BOOL Flip)
{
    struct scale_request Result;

    Result.x.step = (DOUBLE)Size->Width / Size->TargetWidth;
    Result.y.step = (DOUBLE)Size->Height / Size->TargetHeight;
    Result.x.center = Half ? Result.x.step / 2 - 0.5 : 0;
    Result.y.center = Half ? Result.y.step / 2 - 0.5 : 0;
    Result.x.dst_count = Size->TargetWidth;
    Result.y.dst_count = Size->TargetHeight;
    Result.x.src_size = Size->Width;
    Result.y.src_size = Size->Height;
    Result.mode = Mode;
    Result.flip = Flip;
    return Result;
}

static void Scale(const ARGB *Source, ARGB *Target, const SIZES *Size, InterpolationMode Mode, BOOL Half, BOOL Flip,
                  enum scale_tier Tier)
{
    PICTURE Picture = { Source, Size->Width, Size->Height, Target, Size->TargetWidth, Size->TargetHeight };
    struct scale_request What = Request(Size, Mode, Half, Flip);

    memset(Target, 0xCD, (size_t)Size->TargetWidth * Size->TargetHeight * sizeof(ARGB));
    HOST_CHECK_EQUAL(scale_picture(&What, Tier, Read, Write, &Picture), Ok);
    HOST_CHECK_EQUAL(Picture.NextTarget, Size->TargetHeight);
    HOST_CHECK_EQUAL(Blocks, 0);
}

static double Tent(double X)
{
    X = fabs(X);
    return X < 1 ? 1 - X : 0;
}

static double Cubic(double A, double X)
{
    X = fabs(X);
    if (X < 1)
        return (A + 2) * X * X * X - (A + 3) * X * X + 1;
    return X < 2 ? A * X * X * X - 5 * A * X * X + 8 * A * X - 4 * A : 0;
}

static double Boxed(BOOL IsCubic, double Shrink, double Distance)
{
    double Sum = 0, X;
    int Index;

    for (Index = 0; Index < 64; ++Index)
    {
        X = (Distance - 0.5 + (Index + 0.5) / 64) / Shrink;
        Sum += IsCubic ? Cubic(-1, X) : Tent(X);
    }
    return Sum / 64;
}

static double Weight(InterpolationMode Mode, enum scale_tier Tier, double Step, double Distance)
{
    double Shrink = Step > 1 ? Step : 1, Low, High;

    if (Mode == InterpolationModeBilinear)
        return Tent(Distance);
    if (Tier == SCALE_TIER_SSE2)
    {
        if (Mode == InterpolationModeBicubic)
            return Cubic(-0.5, Distance);
        return Boxed(Mode == InterpolationModeHighQualityBicubic, Shrink, Distance);
    }
    if (Mode == InterpolationModeBicubic || Step <= 1)
        return Tent(Distance);
    Low = Distance - 0.5 > -Step / 2 ? Distance - 0.5 : -Step / 2;
    High = Distance + 0.5 < Step / 2 ? Distance + 0.5 : Step / 2;
    return High > Low ? High - Low : 0;
}

static double *Matrix(const struct scale_axis *Axis, InterpolationMode Mode, BOOL Flip, enum scale_tier Tier)
{
    double *Result = calloc((size_t)Axis->dst_count * Axis->src_size, sizeof(double)), *Row, Sum, Center, Value;
    double Reach = 2 * (Axis->step > 1 ? Axis->step : 1) + 2;
    int Index, Source, Folded, Pass;

    for (Index = 0; Index < Axis->dst_count; ++Index)
    {
        Row = Result + (size_t)Index * Axis->src_size;
        Center = Axis->center + Index * Axis->step;
        Sum = 1;
        for (Pass = 0; Pass < 2; ++Pass)
        {
            double Total = 0;
            for (Source = (int)floor(Center - Reach); Source <= (int)ceil(Center + Reach); ++Source)
            {
                Value = Weight(Mode, Tier, Axis->step, Source - Center) / Sum;
                Total += Value;
                Folded = Source;
                if (Flip)
                {
                    Folded = ((Source % (2 * Axis->src_size)) + 2 * Axis->src_size) % (2 * Axis->src_size);
                    if (Folded >= Axis->src_size)
                        Folded = 2 * Axis->src_size - 1 - Folded;
                }
                if (Pass == 1 && Folded >= 0 && Folded < Axis->src_size)
                    Row[Folded] += Value;
            }
            Sum = Total;
        }
    }
    return Result;
}

static double *Reference(const ARGB *Source, const SIZES *Size, InterpolationMode Mode, BOOL Half, BOOL Flip,
                         enum scale_tier Tier)
{
    BOOL Same = Size->Width == Size->TargetWidth && Size->Height == Size->TargetHeight;
    struct scale_request What = Request(Size, Mode, Half, Flip);
    InterpolationMode Used = Same ? InterpolationModeBilinear : Mode;
    double *Columns = Matrix(&What.x, Used, Flip, Tier), *Rows = Matrix(&What.y, Used, Flip, Tier);
    double *Between = calloc((size_t)Size->TargetWidth * Size->Height * 4, sizeof(double));
    double *Result = calloc((size_t)Size->TargetWidth * Size->TargetHeight * 4, sizeof(double));
    double *Out, Factor;
    int X, Y, From, Channel;

    for (Y = 0; Y < Size->Height; ++Y)
        for (X = 0; X < Size->TargetWidth; ++X)
            for (From = 0; From < Size->Width; ++From)
            {
                ARGB Pixel = Source[Y * Size->Width + From];
                double Alpha = (Pixel >> 24) / 255.0;

                Factor = Columns[(size_t)X * Size->Width + From];
                if (Factor == 0)
                    continue;
                Out = Between + ((size_t)Y * Size->TargetWidth + X) * 4;
                for (Channel = 0; Channel < 3; ++Channel)
                    Out[Channel] += Factor * Alpha * ((Pixel >> (8 * Channel)) & 0xFF);
                Out[3] += Factor * (Pixel >> 24);
            }
    for (Y = 0; Y < Size->TargetHeight; ++Y)
        for (From = 0; From < Size->Height; ++From)
        {
            Factor = Rows[(size_t)Y * Size->Height + From];
            if (Factor == 0)
                continue;
            for (X = 0; X < Size->TargetWidth * 4; ++X)
                Result[(size_t)Y * Size->TargetWidth * 4 + X] += Factor * Between[(size_t)From * Size->TargetWidth * 4 + X];
        }
    for (X = 0; X < Size->TargetWidth * Size->TargetHeight; ++X)
    {
        Out = Result + (size_t)X * 4;
        Out[3] = fmin(255, fmax(0, Out[3]));
        for (Channel = 0; Channel < 3; ++Channel)
            Out[Channel] = fmin(Out[3], fmax(0, Out[Channel]));
    }
    free(Columns);
    free(Rows);
    free(Between);
    return Result;
}

static void CheckFormula(const ARGB *Source, const SIZES *Size, InterpolationMode Mode, BOOL Half, BOOL Flip,
                         enum scale_tier Tier, double Tolerance)
{
    double *Expected = Reference(Source, Size, Mode, Half, Flip, Tier), Worst = 0, Error;
    ARGB *Target = malloc((size_t)Size->TargetWidth * Size->TargetHeight * sizeof(ARGB));
    int Index, Channel;

    Scale(Source, Target, Size, Mode, Half, Flip, Tier);
    for (Index = 0; Index < Size->TargetWidth * Size->TargetHeight; ++Index)
        for (Channel = 0; Channel < 4; ++Channel)
        {
            Error = fabs(Expected[(size_t)Index * 4 + Channel] - ((Target[Index] >> (8 * Channel)) & 0xFF));
            Worst = fmax(Worst, Error);
        }
    if (Worst > Tolerance)
        printf("%dx%d to %dx%d, mode %d, half %d, flip %d, tier %d: off by %.2f\n", Size->Width, Size->Height,
               Size->TargetWidth, Size->TargetHeight, Mode, Half, Flip, Tier, Worst);
    HOST_CHECK(Worst <= Tolerance);
    free(Expected);
    free(Target);
}

static void Fill(ARGB *Rows, const BYTE *Row, int Width)
{
    int Index;

    for (Index = 0; Index < Width * 8; ++Index)
        Rows[Index] = GREY(Row[Index % Width]);
}

static void CheckRow(const BYTE *Row, int Width, InterpolationMode Mode, BOOL Flip, enum scale_tier Tier,
                     const BYTE *Values, const BYTE *Alphas, int TargetWidth, int Tolerance)
{
    ARGB Source[24 * 8], Target[24 * 8];
    SIZES Size = { Width, 8, TargetWidth, 8 };
    int Index, Value, Alpha;

    Fill(Source, Row, Width);
    Scale(Source, Target, &Size, Mode, TRUE, Flip, Tier);
    for (Index = 0; Index < TargetWidth; ++Index)
    {
        ARGB Pixel = Target[3 * TargetWidth + Index];

        Value = Pixel & 0xFF;
        Alpha = Pixel >> 24;
        if (abs(Value - Values[Index]) > Tolerance || abs(Alpha - (Alphas ? Alphas[Index] : 255)) > Tolerance)
            printf("mode %d, tier %d, pixel %d: %d/%d, not %d/%d\n", Mode, Tier, Index, Value, Alpha, Values[Index],
                   Alphas ? Alphas[Index] : 255);
        HOST_CHECK(abs(Value - Values[Index]) <= Tolerance);
        HOST_CHECK(abs(Alpha - (Alphas ? Alphas[Index] : 255)) <= Tolerance);
        HOST_CHECK(((Pixel >> 8) & 0xFF) == (ARGB)Value && ((Pixel >> 16) & 0xFF) == (ARGB)Value);
    }
}

static const BYTE Up[6] = { 0, 0, 255, 0, 0, 0 };

static void TestAverage(void)
{
    static const BYTE Expected[6] = { 0, 0, 64, 0, 0, 0 };
    BYTE Row[24] = { 0 };

    Row[Impulse] = 255;
    CheckRow(Row, 24, InterpolationModeHighQualityBicubic, TRUE, SCALE_TIER_INTEGER, Expected, NULL, 6, 1);
    CheckRow(Row, 24, InterpolationModeHighQualityBilinear, TRUE, SCALE_TIER_INTEGER, Expected, NULL, 6, 1);
}

static void TestBilinearUp(void)
{
    static const BYTE Expected[24] = { 0, 0, 0, 0, 0, 0, 32, 96, 159, 223, 223, 159, 96, 32 };

    CheckRow(Up, 6, InterpolationModeBilinear, TRUE, SCALE_TIER_INTEGER, Expected, NULL, 24, 2);
    CheckRow(Up, 6, InterpolationModeBicubic, TRUE, SCALE_TIER_INTEGER, Expected, NULL, 24, 2);
    CheckRow(Up, 6, InterpolationModeHighQualityBicubic, TRUE, SCALE_TIER_INTEGER, Expected, NULL, 24, 2);
}

static void TestBilinearSkips(void)
{
    static const BYTE Expected[6] = { 0 };
    BYTE Row[24] = { 0 };

    Row[Impulse] = 255;
    CheckRow(Row, 24, InterpolationModeBilinear, TRUE, SCALE_TIER_INTEGER, Expected, NULL, 6, 0);
}

static void TestClampEdges(void)
{
    static const BYTE Expected[24] = { 0, 0, 0, 0, 0, 0, 32, 96, 159, 223, 223, 159, 96, 32 };
    BYTE Alphas[24];

    memset(Alphas, 255, sizeof(Alphas));
    Alphas[0] = Alphas[23] = 159;
    Alphas[1] = Alphas[22] = 223;
    CheckRow(Up, 6, InterpolationModeBilinear, FALSE, SCALE_TIER_INTEGER, Expected, Alphas, 24, 2);
}

static void HalfTransparent(ARGB *Source, ARGB Left, ARGB Right)
{
    int Index;

    for (Index = 0; Index < 16 * 8; ++Index)
        Source[Index] = Index % 16 < 8 ? Left : Right;
}

static void TestAlpha(void)
{
    static const int Alphas[5] = { 0, 0, 128, 255, 255 };
    static const SIZES Size = { 16, 8, 5, 8 };
    ARGB Source[16 * 8], Target[5 * 8];
    int Index;

    HalfTransparent(Source, 0x00FFFFFF, GREY(100));
    Scale(Source, Target, &Size, InterpolationModeHighQualityBilinear, TRUE, TRUE, SCALE_TIER_INTEGER);
    for (Index = 0; Index < 5 * 8; ++Index)
    {
        ARGB Pixel = Target[Index], Alpha = Pixel >> 24;

        HOST_CHECK(abs((int)Alpha - Alphas[Index % 5]) <= 2);
        HOST_CHECK((Pixel & 0xFF) <= Alpha && ((Pixel >> 8) & 0xFF) <= Alpha && ((Pixel >> 16) & 0xFF) <= Alpha);
        HOST_CHECK(abs((int)(Pixel & 0xFF) - (int)Alpha * 100 / 255) <= 2);
    }
}

static const SIZES RandomSizes[] = { { 96, 60, 48, 30 }, { 96, 60, 40, 53 }, { 96, 60, 96, 30 }, { 96, 60, 200, 90 },
                                     { 96, 60, 1, 1 }, { 96, 60, 96, 60 }, { 95, 59, 37, 201 } };
static const SIZES ExtremeSizes[] = { { 1, 1, 300, 200 }, { 4000, 3, 16, 3 }, { 3, 3, 4000, 3 }, { 2, 1, 5, 7 },
                                      { 1024, 256, 4, 1 }, { 3, 200, 3, 1 } };

static ARGB *RandomPicture(const SIZES *Size, unsigned Seed)
{
    ARGB *Picture = malloc((size_t)Size->Width * Size->Height * sizeof(ARGB));
    int Index;

    srand(Seed);
    for (Index = 0; Index < Size->Width * Size->Height; ++Index)
    {
        Picture[Index] = (ARGB)rand() << 16 ^ (ARGB)rand();
        if (rand() % 4 == 0)
            Picture[Index] |= 0xFF000000;
        else if (rand() % 4 == 0)
            Picture[Index] &= 0x00FFFFFF;
    }
    return Picture;
}

static void TestRandom(void)
{
    static const InterpolationMode Modes[] = { InterpolationModeBilinear, InterpolationModeHighQualityBicubic };
    int Index, Mode;

    for (Index = 0; Index < ARRAY(RandomSizes); ++Index)
        for (Mode = 0; Mode < ARRAY(Modes); ++Mode)
        {
            ARGB *Picture = RandomPicture(&RandomSizes[Index], Index);
            CheckFormula(Picture, &RandomSizes[Index], Modes[Mode], TRUE, TRUE, SCALE_TIER_INTEGER,
                         RandomSizes[Index].TargetWidth == 1 ? 6 : 2);
            CheckFormula(Picture, &RandomSizes[Index], Modes[Mode], FALSE, FALSE, SCALE_TIER_INTEGER,
                         RandomSizes[Index].TargetWidth == 1 ? 6 : 2);
            free(Picture);
        }
}

static double Coarseness(const SIZES *Size)
{
    double Shrink = fmax((double)Size->Width / Size->TargetWidth, (double)Size->Height / Size->TargetHeight);

    return Shrink > 128 ? 12 : Shrink > 16 ? 6 : 2;
}

static void TestExtremes(void)
{
    int Index;

    for (Index = 0; Index < ARRAY(ExtremeSizes); ++Index)
    {
        const SIZES *Size = &ExtremeSizes[Index];
        ARGB *Picture = RandomPicture(Size, Index);

        CheckFormula(Picture, Size, InterpolationModeBilinear, TRUE, TRUE, SCALE_TIER_INTEGER, 2);
        CheckFormula(Picture, Size, InterpolationModeHighQualityBicubic, TRUE, TRUE, SCALE_TIER_INTEGER, Coarseness(Size));
        CheckFormula(Picture, Size, InterpolationModeHighQualityBicubic, TRUE, FALSE, SCALE_TIER_INTEGER, Coarseness(Size));
        free(Picture);
    }
}

static void TestSolid(enum scale_tier Tier)
{
    static const InterpolationMode Modes[] = { InterpolationModeBilinear, InterpolationModeBicubic,
                                               InterpolationModeHighQualityBilinear, InterpolationModeHighQualityBicubic };
    int Index, Mode, Pixel;

    for (Index = 0; Index < ARRAY(RandomSizes) + ARRAY(ExtremeSizes); ++Index)
    {
        const SIZES *Size = Index < ARRAY(RandomSizes) ? &RandomSizes[Index] : &ExtremeSizes[Index - ARRAY(RandomSizes)];
        ARGB *Source = malloc((size_t)Size->Width * Size->Height * sizeof(ARGB));
        ARGB *Target = malloc((size_t)Size->TargetWidth * Size->TargetHeight * sizeof(ARGB));

        memset(Source, 0xFF, (size_t)Size->Width * Size->Height * sizeof(ARGB));
        for (Mode = 0; Mode < ARRAY(Modes); ++Mode)
        {
            Scale(Source, Target, Size, Modes[Mode], TRUE, TRUE, Tier);
            for (Pixel = 0; Pixel < Size->TargetWidth * Size->TargetHeight; ++Pixel)
                HOST_CHECK_EQUAL(Target[Pixel], 0xFFFFFFFF);
        }
        free(Source);
        free(Target);
    }
}

static void TestWindow(enum scale_tier Tier)
{
    static const SIZES Full = { 96, 60, 64, 40 };
    ARGB *Source = RandomPicture(&Full, 5), Whole[64 * 40], Part[20 * 20];
    PICTURE Picture = { Source, 96, 60, Part, 20, 20 };
    struct scale_request What = Request(&Full, InterpolationModeHighQualityBicubic, TRUE, TRUE);
    int Row;

    Scale(Source, Whole, &Full, What.mode, TRUE, TRUE, Tier);
    What.x.center += 10 * What.x.step;
    What.y.center += 5 * What.y.step;
    What.x.dst_count = What.y.dst_count = 20;
    HOST_CHECK_EQUAL(scale_picture(&What, Tier, Read, Write, &Picture), Ok);
    for (Row = 0; Row < 20; ++Row)
        HOST_CHECK(!memcmp(Part + Row * 20, Whole + (Row + 5) * 64 + 10, 20 * sizeof(ARGB)));
    free(Source);
}

static void TestReadOrder(enum scale_tier Tier)
{
    static const SIZES Sizes[] = { { 40, 500, 40, 700 }, { 40, 500, 20, 90 }, { 40, 500, 40, 500 }, { 40, 500, 7, 3 } };
    static const InterpolationMode Modes[] = { InterpolationModeBilinear, InterpolationModeHighQualityBicubic };
    int Index, Mode;

    for (Index = 0; Index < ARRAY(Sizes); ++Index)
        for (Mode = 0; Mode < ARRAY(Modes); ++Mode)
        {
            ARGB *Source = RandomPicture(&Sizes[Index], Index), Target[40 * 700];
            PICTURE Picture = { Source, 40, 500, Target, Sizes[Index].TargetWidth, Sizes[Index].TargetHeight };
            struct scale_request What = Request(&Sizes[Index], Modes[Mode], TRUE, TRUE);

            HOST_CHECK_EQUAL(scale_picture(&What, Tier, Read, Write, &Picture), Ok);
            HOST_CHECK(Picture.Reads >= 1 && Picture.Reads <= 500 / SCALE_BAND_ROWS + 1);
            free(Source);
        }
}

static void TestNarrow(enum scale_tier Tier)
{
    static const SIZES Size = { 40, 600, 4, 700 };
    ARGB *Source = RandomPicture(&Size, 3), Target[4 * 700];
    PICTURE Picture = { Source, 40, 600, Target, 4, 700 };
    struct scale_request What = Request(&Size, InterpolationModeBilinear, FALSE, FALSE);

    What.x.step = 0.25;
    HOST_CHECK_EQUAL(scale_picture(&What, Tier, Read, Write, &Picture), Ok);
    HOST_CHECK_EQUAL(Picture.Reads, 1);
    HOST_CHECK_EQUAL(Picture.Writes, 1);
    free(Source);
}

static void TestFailures(enum scale_tier Tier)
{
    static const SIZES Size = { 96, 60, 40, 80 };
    ARGB *Source = RandomPicture(&Size, 1), Target[40 * 80];
    struct scale_request What = Request(&Size, InterpolationModeHighQualityBicubic, TRUE, TRUE);
    int Count, Index;

    Allocations = 0;
    Scale(Source, Target, &Size, What.mode, TRUE, TRUE, Tier);
    Count = Allocations;
    HOST_CHECK(Count >= 1);
    for (Index = 1; Index <= Count; ++Index)
    {
        PICTURE Picture = { Source, 96, 60, Target, 40, 80 };

        Allocations = 0;
        FailAt = Index;
        HOST_CHECK_EQUAL(scale_picture(&What, Tier, Read, Write, &Picture), OutOfMemory);
        HOST_CHECK_EQUAL(Blocks, 0);
        HOST_CHECK_EQUAL(Picture.NextTarget, 0);
    }
    FailAt = 0;
    for (Index = 0; Index < 2; ++Index)
    {
        PICTURE Picture = { Source, 96, 60, Target, 40, 80 };

        if (Index)
            Picture.ReadStatus = WrongState;
        else
            Picture.WriteStatus = Win32Error;
        HOST_CHECK_EQUAL(scale_picture(&What, Tier, Read, Write, &Picture), Index ? WrongState : Win32Error);
        HOST_CHECK_EQUAL(Blocks, 0);
    }
    free(Source);
}

static void TestRefused(enum scale_tier Tier)
{
    static const SIZES Size = { 96, 60, 40, 80 };
    ARGB *Source = RandomPicture(&Size, 1), Target[40 * 80];
    const struct scale_request Good = Request(&Size, InterpolationModeHighQualityBicubic, TRUE, TRUE);
    const double Bad[] = { 0, -1, 256.5, NAN, INFINITY };
    int Index;

    for (Index = 0; Index < 2 * ARRAY(Bad) + 3; ++Index)
    {
        PICTURE Picture = { Source, 96, 60, Target, 40, 80 };
        struct scale_request What = Good;

        if (Index < 2 * ARRAY(Bad))
            *(Index % 2 ? &What.x.step : &What.y.step) = Bad[Index / 2];
        else if (Index == 2 * ARRAY(Bad))
            What.x.center = NAN;
        else if (Index == 2 * ARRAY(Bad) + 1)
            What.y.center = 100;
        else
            What.mode = InterpolationModeNearestNeighbor;
        HOST_CHECK_EQUAL(scale_picture(&What, Tier, Read, Write, &Picture), NotImplemented);
        HOST_CHECK(Picture.Reads == 0 && Picture.NextTarget == 0 && Blocks == 0);
    }
    free(Source);
}

static void TestFarAway(enum scale_tier Tier)
{
    static const SIZES Size = { 96, 60, 40, 80 };
    ARGB *Source = RandomPicture(&Size, 1), Target[40 * 80];
    const double Centers[] = { -1e30, -500, 500, 1e30 };
    int Index, Pixel;

    for (Index = 0; Index < ARRAY(Centers); ++Index)
    {
        PICTURE Picture = { Source, 96, 60, Target, 40, 80 };
        struct scale_request What = Request(&Size, InterpolationModeHighQualityBicubic, TRUE, FALSE);

        What.x.center = Centers[Index];
        HOST_CHECK_EQUAL(scale_picture(&What, Tier, Read, Write, &Picture), Ok);
        for (Pixel = 0; Pixel < 40 * 80; ++Pixel)
            HOST_CHECK_EQUAL(Target[Pixel], 0);
    }
    free(Source);
}

static void TestUnscaled(enum scale_tier Tier)
{
    static const InterpolationMode Modes[] = { InterpolationModeBilinear, InterpolationModeBicubic,
                                               InterpolationModeHighQualityBilinear, InterpolationModeHighQualityBicubic };
    static const SIZES Size = { 95, 59, 95, 59 };
    ARGB *Source = RandomPicture(&Size, 1), Target[95 * 59];
    int Mode, Index, Wrong;

    for (Index = 0; Index < 95 * 59; ++Index)
        Source[Index] |= 0xFF000000;
    for (Mode = 0; Mode < ARRAY(Modes); ++Mode)
    {
        PICTURE Picture = { Source, 95, 59, Target, 95, 59 };
        struct scale_request What = Request(&Size, Modes[Mode], TRUE, FALSE);

        What.x.center = -2;
        What.y.center = -3;
        HOST_CHECK_EQUAL(scale_picture(&What, Tier, Read, Write, &Picture), Ok);
        for (Wrong = Index = 0; Index < 95 * 59; ++Index)
            Wrong += Target[Index] != (Index % 95 < 2 || Index / 95 < 3 ? 0 : Source[Index - 3 * 95 - 2]);
        HOST_CHECK_MSG(Wrong == 0, "tier %d, mode %d: %d wrong pixels", Tier, Modes[Mode], Wrong);
    }
    free(Source);
}

static void TestWindowsModes(void)
{
    static const struct
    {
        InterpolationMode Mode;
        BYTE Expected[6];
    } Down[] = { { InterpolationModeBilinear, { 0 } }, { InterpolationModeBicubic, { 0 } },
                 { InterpolationModeHighQualityBilinear, { 0, 0, 40, 24 } },
                 { InterpolationModeHighQualityBicubic, { 0, 0, 49, 30 } }, { InterpolationModeHighQuality, { 0, 0, 49, 30 } } };
    static const BYTE SharpUp[24] = { 0, 0, 0, 0, 0, 3, 50, 114, 177, 215, 216, 179, 117, 52, 4 };
    static const BYTE CubicUp[24] = { 0, 0, 0, 0, 0, 0, 23, 99, 185, 245, 245, 185, 99, 23 };
    static const BYTE WideUp[24] = { 0, 0, 0, 0, 2, 18, 50, 98, 155, 187, 187, 155, 98, 50, 18, 2 };
    BYTE Row[24] = { 0 }, Alphas[24];
    int Index;

    Row[Impulse] = 255;
    for (Index = 0; Index < ARRAY(Down); ++Index)
        CheckRow(Row, 24, Down[Index].Mode, TRUE, SCALE_TIER_SSE2, Down[Index].Expected, NULL, 6, 2);
    CheckRow(Up, 6, InterpolationModeHighQualityBicubic, TRUE, SCALE_TIER_SSE2, SharpUp, NULL, 24, 2);
    memset(Alphas, 255, sizeof(Alphas));
    Alphas[0] = Alphas[23] = 166;
    Alphas[1] = Alphas[22] = 233;
    CheckRow(Up, 6, InterpolationModeBicubic, FALSE, SCALE_TIER_SSE2, CubicUp, Alphas, 24, 2);
    Alphas[0] = Alphas[23] = 157;
    Alphas[1] = Alphas[22] = 205;
    Alphas[2] = Alphas[21] = 237;
    Alphas[3] = Alphas[20] = 253;
    CheckRow(Up, 6, InterpolationModeHighQualityBilinear, FALSE, SCALE_TIER_SSE2, WideUp, Alphas, 24, 2);
}

static void TestWindowsAlpha(void)
{
    static const int Alphas[5] = { 0, 0, 127, 255, 255 }, Values[5] = { 0, 0, 50, 108, 100 };
    static const SIZES Size = { 16, 8, 5, 8 };
    ARGB Source[16 * 8], Target[5 * 8];
    int Index;

    HalfTransparent(Source, 0x00FFFFFF, GREY(100));
    Scale(Source, Target, &Size, InterpolationModeHighQualityBicubic, TRUE, TRUE, SCALE_TIER_SSE2);
    for (Index = 0; Index < 5 * 8; ++Index)
    {
        HOST_CHECK(abs((int)(Target[Index] >> 24) - Alphas[Index % 5]) <= 2);
        HOST_CHECK(abs((int)(Target[Index] & 0xFF) - Values[Index % 5]) <= 2);
    }
}

static void CheckFormulas(const SIZES *Sizes, int Count, int Skip)
{
    static const InterpolationMode Modes[] = { InterpolationModeBilinear, InterpolationModeBicubic,
                                               InterpolationModeHighQualityBilinear, InterpolationModeHighQualityBicubic };
    int Index, Mode, Options;

    for (Index = Skip; Index < Count; Index += 2)
    {
        ARGB *Picture = RandomPicture(&Sizes[Index], Index);

        for (Mode = 0; Mode < ARRAY(Modes); ++Mode)
            for (Options = 0; Options < 4; ++Options)
                CheckFormula(Picture, &Sizes[Index], Modes[Mode], Options & 1, Options >> 1, SCALE_TIER_SSE2, 2);
        free(Picture);
    }
}

static void TestFormulasA(void) { CheckFormulas(RandomSizes, ARRAY(RandomSizes), 0); }
static void TestFormulasB(void) { CheckFormulas(RandomSizes, ARRAY(RandomSizes), 1); }
static void TestFormulasC(void) { CheckFormulas(ExtremeSizes, ARRAY(ExtremeSizes), 0); }
static void TestFormulasD(void) { CheckFormulas(ExtremeSizes, ARRAY(ExtremeSizes), 1); }

static void TestOvershoot(void)
{
    static const SIZES Sizes[] = { { 32, 24, 77, 50 }, { 32, 24, 21, 17 }, { 32, 24, 32, 24 } };
    ARGB Source[32 * 24];
    int Index, Pixel, Pattern;

    for (Pattern = 0; Pattern < 3; ++Pattern)
    {
        for (Pixel = 0; Pixel < 32 * 24; ++Pixel)
        {
            int X = Pixel % 32, Y = Pixel / 32;
            BOOL Bright = Pattern == 0 ? X & 1 : Pattern == 1 ? Y & 1 : (X ^ Y) & 1;

            Source[Pixel] = Bright ? 0xFFFFFFFF : Pattern == 2 ? 0 : 0xFF000000;
        }
        for (Index = 0; Index < ARRAY(Sizes); ++Index)
        {
            CheckFormula(Source, &Sizes[Index], InterpolationModeHighQualityBicubic, TRUE, TRUE, SCALE_TIER_SSE2, 2);
            CheckFormula(Source, &Sizes[Index], InterpolationModeBicubic, TRUE, FALSE, SCALE_TIER_SSE2, 2);
        }
    }
}

int main(int argc, char **argv)
{
    static const struct
    {
        const char *Name;
        void (*Test)(void);
    } Tests[] = { { "Average", TestAverage }, { "BilinearUp", TestBilinearUp }, { "BilinearSkips", TestBilinearSkips },
                  { "ClampEdges", TestClampEdges }, { "Alpha", TestAlpha }, { "Random", TestRandom },
                  { "Extremes", TestExtremes },
                  { "WindowsModes", TestWindowsModes }, { "WindowsAlpha", TestWindowsAlpha }, { "FormulasA", TestFormulasA },
                  { "FormulasB", TestFormulasB }, { "FormulasC", TestFormulasC }, { "FormulasD", TestFormulasD },
                  { "Overshoot", TestOvershoot } };
    static const struct
    {
        const char *Name;
        void (*Test)(enum scale_tier Tier);
    } Both[] = { { "Solid", TestSolid }, { "Window", TestWindow }, { "ReadOrder", TestReadOrder }, { "Narrow", TestNarrow },
                 { "Failures", TestFailures }, { "Refused", TestRefused }, { "FarAway", TestFarAway },
                 { "Unscaled", TestUnscaled } };
    int Index;

    for (Index = 0; Index < ARRAY(Tests); ++Index)
        if (argc < 2 || !strcmp(argv[1], Tests[Index].Name))
            Tests[Index].Test();
    for (Index = 0; Index < ARRAY(Both); ++Index)
        if (argc < 2 || !strcmp(argv[1], Both[Index].Name))
        {
            Both[Index].Test(SCALE_TIER_INTEGER);
            Both[Index].Test(SCALE_TIER_SSE2);
        }
    return HOST_CHECK_DONE();
}
