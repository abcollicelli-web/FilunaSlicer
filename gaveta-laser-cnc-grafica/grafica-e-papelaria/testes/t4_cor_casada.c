// T4 — "cor casada": a cor da bobina sai igual no papel? Usa a LittleCMS (MIT) como o Filuna usaria.
// Para cada cor: sRGB -> perfil da impressora (CMYK) -> de volta para Lab, e mede a diferença (DeltaE 2000).
// Abaixo de 2 = olho não vê; 2 a 5 = parecida; acima de 5 = diferente (fora do que a tinta alcança).
#include <lcms2.h>
#include <stdio.h>
#include <stdlib.h>
static void hex2rgb(const char* h, double v[3]) { unsigned r, g, b; sscanf(h, "%02x%02x%02x", &r, &g, &b); v[0] = r; v[1] = g; v[2] = b; }
int main(int argc, char** argv) {
    if (argc < 3) { fprintf(stderr, "uso: t4 perfil.icc RRGGBB:nome ...\n"); return 2; }
    cmsHPROFILE srgb = cmsCreate_sRGBProfile(), lab = cmsCreateLab4Profile(NULL), prn = cmsOpenProfileFromFile(argv[1], "r");
    if (!prn) { fprintf(stderr, "perfil não abriu\n"); return 1; }
    cmsHTRANSFORM a_lab = cmsCreateTransform(srgb, TYPE_RGB_DBL, lab, TYPE_Lab_DBL, INTENT_RELATIVE_COLORIMETRIC, 0);
    // prova de cor: sRGB -> CMYK (relativa, com compensação de ponto preto) -> Lab
    cmsHTRANSFORM a_cmyk = cmsCreateTransform(srgb, TYPE_RGB_DBL, prn, TYPE_CMYK_DBL, INTENT_RELATIVE_COLORIMETRIC, cmsFLAGS_BLACKPOINTCOMPENSATION);
    cmsHTRANSFORM cmyk_lab = cmsCreateTransform(prn, TYPE_CMYK_DBL, lab, TYPE_Lab_DBL, INTENT_RELATIVE_COLORIMETRIC, 0);
    printf("{\"perfil\":\"%s\",\"cores\":[", argv[1]);
    for (int i = 2; i < argc; i++) {
        double rgb[3], rgbn[3], cmyk[4]; cmsCIELab l0, l1;
        hex2rgb(argv[i], rgb); for (int k = 0; k < 3; k++) rgbn[k] = rgb[k] / 255.0;
        cmsDoTransform(a_lab, rgbn, &l0, 1);
        cmsDoTransform(a_cmyk, rgbn, cmyk, 1);
        cmsDoTransform(cmyk_lab, cmyk, &l1, 1);
        double de = cmsCIE2000DeltaE(&l0, &l1, 1, 1, 1);
        printf("%s{\"cor\":\"%s\",\"dE2000\":%.2f,\"cmyk\":[%.0f,%.0f,%.0f,%.0f]}", i > 2 ? "," : "", argv[i], de, cmyk[0], cmyk[1], cmyk[2], cmyk[3]);
    }
    printf("]}\n");
    return 0;
}
