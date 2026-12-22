// Le présentateur ne règle que les échéances des échanges vidéo.
// Toutes les durées sont en nanosecondes, sans lecture de l'horloge du jeu.
#include "psx_video_timing.h"

/* Match the engine's PAL field period. The menu labels use nominal 50 Hz.
 * Only the presentation thread uses this constant. No guest clock writes. */
enum {
    HD_HZ = 50,
    HD_PAS_NS = (UINT64_C(1000000000) * PSX_VBLANK_CYCLES_PAL + PSX_BOARD_CPU_HZ / 2)
                / PSX_BOARD_CPU_HZ
};

typedef struct {
    uint64_t prochain, retard;
} HdHorloge;

static uint64_t hd_planifier(HdHorloge *h, uint64_t now, int duree, int reserve) {
    // Reset the presentation timeline on a stall or a scene change.
    const uint64_t pas = HD_PAS_NS;
    if (!h->prochain || now > h->prochain + pas || h->prochain > now + pas) {
        h->prochain = now + 2000000;
        h->retard = 0;
    } else if (now > h->prochain) {
        // Une source en retard ne doit pas provoquer deux échanges
        // simultanés. Résorber le décalage quand la file se remplit.
        h->retard += now - h->prochain;
        // Mémoriser aussi les retards cumulés sur plusieurs dessins.
        // La limite évite de poursuivre un retard ancien après une pause.
        if (h->retard > 6 * pas) {
            h->retard = 6 * pas;
        }
        h->prochain = now;
    } else if (h->retard && h->prochain > now + 3000000) {
        // Jusqu'à 4 % quand le moteur recommence à fournir ses images
        // en avance. Ne jamais produire de nouveau pas de jeu.
        uint64_t plafond = h->retard > pas ? 800000 : 400000;
        uint64_t avance = h->retard < plafond ? h->retard : plafond;
        h->prochain -= avance;
        h->retard -= avance;
    }
    uint64_t debut = h->prochain;
    if (reserve) {
        // Une pose de réserve à l'entrée évite d'attendre 30 ms au
        // milieu du tour quand le jeu livre deux pas d'un seul coup.
        debut += pas;
        h->retard = 0;
    }
    h->prochain = debut + duree * pas;
    return debut;
}
