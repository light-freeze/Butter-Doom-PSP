//
// Copyright(C) 2005-2014 Simon Howard
// Copyright(C) 2014 Fabian Greffrath
//
// This program is free software; you can redistribute it and/or
// modify it under the terms of the GNU General Public License
// as published by the Free Software Foundation; either version 2
// of the License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
//
// Parses [CODEPTR] sections in BEX files
//

// DoomPSP: from Crispy Doom, with vanilla's actions only.

#ifdef __PSP__

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "d_items.h"
#include "info.h"
#include "sounds.h"

#include "deh_io.h"
#include "deh_main.h"

void A_Light0();
void A_WeaponReady();
void A_Lower();
void A_Raise();
void A_Punch();
void A_ReFire();
void A_FirePistol();
void A_Light1();
void A_FireShotgun();
void A_Light2();
void A_FireShotgun2();
void A_CheckReload();
void A_OpenShotgun2();
void A_LoadShotgun2();
void A_CloseShotgun2();
void A_FireCGun();
void A_GunFlash();
void A_FireMissile();
void A_Saw();
void A_FirePlasma();
void A_BFGsound();
void A_FireBFG();
void A_BFGSpray();
void A_Explode();
void A_Pain();
void A_PlayerScream();
void A_Fall();
void A_XScream();
void A_Look();
void A_Chase();
void A_FaceTarget();
void A_PosAttack();
void A_Scream();
void A_SPosAttack();
void A_VileChase();
void A_VileStart();
void A_VileTarget();
void A_VileAttack();
void A_StartFire();
void A_Fire();
void A_FireCrackle();
void A_Tracer();
void A_SkelWhoosh();
void A_SkelFist();
void A_SkelMissile();
void A_FatRaise();
void A_FatAttack1();
void A_FatAttack2();
void A_FatAttack3();
void A_BossDeath();
void A_CPosAttack();
void A_CPosRefire();
void A_TroopAttack();
void A_SargAttack();
void A_HeadAttack();
void A_BruisAttack();
void A_SkullAttack();
void A_Metal();
void A_SpidRefire();
void A_BabyMetal();
void A_BspiAttack();
void A_Hoof();
void A_CyberAttack();
void A_PainAttack();
void A_PainDie();
void A_KeenDie();
void A_BrainPain();
void A_BrainScream();
void A_BrainDie();
void A_BrainAwake();
void A_BrainSpit();
void A_SpawnSound();
void A_SpawnFly();
void A_BrainExplode();

typedef struct {
    const char *mnemonic;
    const actionf_t pointer;
} bex_codeptr_t;

static const bex_codeptr_t bex_codeptrtable[] = {
    {"Light0", {A_Light0}},
    {"WeaponReady", {A_WeaponReady}},
    {"Lower", {A_Lower}},
    {"Raise", {A_Raise}},
    {"Punch", {A_Punch}},
    {"ReFire", {A_ReFire}},
    {"FirePistol", {A_FirePistol}},
    {"Light1", {A_Light1}},
    {"FireShotgun", {A_FireShotgun}},
    {"Light2", {A_Light2}},
    {"FireShotgun2", {A_FireShotgun2}},
    {"CheckReload", {A_CheckReload}},
    {"OpenShotgun2", {A_OpenShotgun2}},
    {"LoadShotgun2", {A_LoadShotgun2}},
    {"CloseShotgun2", {A_CloseShotgun2}},
    {"FireCGun", {A_FireCGun}},
    {"GunFlash", {A_GunFlash}},
    {"FireMissile", {A_FireMissile}},
    {"Saw", {A_Saw}},
    {"FirePlasma", {A_FirePlasma}},
    {"BFGsound", {A_BFGsound}},
    {"FireBFG", {A_FireBFG}},
    {"BFGSpray", {A_BFGSpray}},
    {"Explode", {A_Explode}},
    {"Pain", {A_Pain}},
    {"PlayerScream", {A_PlayerScream}},
    {"Fall", {A_Fall}},
    {"XScream", {A_XScream}},
    {"Look", {A_Look}},
    {"Chase", {A_Chase}},
    {"FaceTarget", {A_FaceTarget}},
    {"PosAttack", {A_PosAttack}},
    {"Scream", {A_Scream}},
    {"SPosAttack", {A_SPosAttack}},
    {"VileChase", {A_VileChase}},
    {"VileStart", {A_VileStart}},
    {"VileTarget", {A_VileTarget}},
    {"VileAttack", {A_VileAttack}},
    {"StartFire", {A_StartFire}},
    {"Fire", {A_Fire}},
    {"FireCrackle", {A_FireCrackle}},
    {"Tracer", {A_Tracer}},
    {"SkelWhoosh", {A_SkelWhoosh}},
    {"SkelFist", {A_SkelFist}},
    {"SkelMissile", {A_SkelMissile}},
    {"FatRaise", {A_FatRaise}},
    {"FatAttack1", {A_FatAttack1}},
    {"FatAttack2", {A_FatAttack2}},
    {"FatAttack3", {A_FatAttack3}},
    {"BossDeath", {A_BossDeath}},
    {"CPosAttack", {A_CPosAttack}},
    {"CPosRefire", {A_CPosRefire}},
    {"TroopAttack", {A_TroopAttack}},
    {"SargAttack", {A_SargAttack}},
    {"HeadAttack", {A_HeadAttack}},
    {"BruisAttack", {A_BruisAttack}},
    {"SkullAttack", {A_SkullAttack}},
    {"Metal", {A_Metal}},
    {"SpidRefire", {A_SpidRefire}},
    {"BabyMetal", {A_BabyMetal}},
    {"BspiAttack", {A_BspiAttack}},
    {"Hoof", {A_Hoof}},
    {"CyberAttack", {A_CyberAttack}},
    {"PainAttack", {A_PainAttack}},
    {"PainDie", {A_PainDie}},
    {"KeenDie", {A_KeenDie}},
    {"BrainPain", {A_BrainPain}},
    {"BrainScream", {A_BrainScream}},
    {"BrainDie", {A_BrainDie}},
    {"BrainAwake", {A_BrainAwake}},
    {"BrainSpit", {A_BrainSpit}},
    {"SpawnSound", {A_SpawnSound}},
    {"SpawnFly", {A_SpawnFly}},
    {"BrainExplode", {A_BrainExplode}},
    {"NULL", {NULL}},
};

static void *DEH_BEXPtrStart(deh_context_t *context, char *line)
{
    char s[10];

    if (sscanf(line, "%9s", s) == 0 || strcmp("[CODEPTR]", s))
    {
	DEH_Warning(context, "Parse error on section start");
    }

    return NULL;
}

static void DEH_BEXPtrParseLine(deh_context_t *context, char *line, void *tag)
{
    state_t *state;
    char *variable_name, *value, frame_str[6];
    int frame_number, i;

    // parse "FRAME nn = mnemonic", where
    // variable_name = "FRAME nn" and value = "mnemonic"
    if (!DEH_ParseAssignment(line, &variable_name, &value))
    {
	DEH_Warning(context, "Failed to parse assignment: %s", line);
	return;
    }

    // parse "FRAME nn", where frame_number = "nn"
    if (sscanf(variable_name, "%5s %32d", frame_str, &frame_number) != 2 ||
        strcasecmp(frame_str, "FRAME"))
    {
	DEH_Warning(context, "Failed to parse assignment: %s", variable_name);
	return;
    }

    if (frame_number < 0 || frame_number >= NUMSTATES)
    {
	DEH_Warning(context, "Invalid frame number: %i", frame_number);
	return;
    }

    state = (state_t *) &states[frame_number];

    for (i = 0; i < arrlen(bex_codeptrtable); i++)
    {
	if (!strcasecmp(bex_codeptrtable[i].mnemonic, value))
	{
	    state->action = bex_codeptrtable[i].pointer;
	    return;
	}
    }

    // Boom's and MBF's. The frame's old action would be the wrong one.
    state->action.acv = NULL;
    DEH_Warning(context, "Unknown action '%s'", value);
}

// Patches for ports with more frames and sounds refer to ones that aren't in
// our tables: replaces those with none. After all patches are loaded.
void DEH_CheckNumbers(void)
{
    int i, j;

#define CHECK(field, count) \
    if ((unsigned int) (field) >= (count)) \
    { \
        (field) = 0; \
    }

    for (i = 0; i < NUMSTATES; i++)
    {
	CHECK(states[i].nextstate, NUMSTATES);
    }

    for (i = 0; i < NUMMOBJTYPES; i++)
    {
	mobjinfo_t *info = &mobjinfo[i];

	CHECK(info->spawnstate, NUMSTATES);
	CHECK(info->seestate, NUMSTATES);
	CHECK(info->painstate, NUMSTATES);
	CHECK(info->meleestate, NUMSTATES);
	CHECK(info->missilestate, NUMSTATES);
	CHECK(info->deathstate, NUMSTATES);
	CHECK(info->xdeathstate, NUMSTATES);
	CHECK(info->raisestate, NUMSTATES);
	CHECK(info->seesound, NUMSFX);
	CHECK(info->attacksound, NUMSFX);
	CHECK(info->painsound, NUMSFX);
	CHECK(info->deathsound, NUMSFX);
	CHECK(info->activesound, NUMSFX);
    }

    for (j = 0; j < NUMWEAPONS; j++)
    {
	CHECK(weaponinfo[j].upstate, NUMSTATES);
	CHECK(weaponinfo[j].downstate, NUMSTATES);
	CHECK(weaponinfo[j].readystate, NUMSTATES);
	CHECK(weaponinfo[j].atkstate, NUMSTATES);
	CHECK(weaponinfo[j].flashstate, NUMSTATES);
    }
#undef CHECK
}

deh_section_t deh_section_bexptr =
{
    "[CODEPTR]",
    NULL,
    DEH_BEXPtrStart,
    DEH_BEXPtrParseLine,
    NULL,
    NULL,
};

#endif
