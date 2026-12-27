#ifndef PG3D_LOC_H
#define PG3D_LOC_H

#include <stdint.h>
#include <string.h>

typedef enum {
	PG3D_LANG_EN = 0,
	PG3D_LANG_PT_BR = 1,
	PG3D_LANG_RU = 2,
	PG3D_LANG_COUNT = 3,
} Pg3dLang;

typedef struct {
	const char *lang_name;
	// Main Menu
	const char *menu_play;
	const char *menu_local;
	const char *audio_on;
	const char *audio_off;
	const char *menu_lang_fmt;
	const char *menu_quit;
	const char *menu_footer_fmt;
	// Lobby
	const char *lobby_title;
	const char *lbl_players;
	const char *lbl_map;
	const char *lbl_mode;
	const char *lbl_bots;
	const char *lbl_weapons;
	const char *lbl_sens;
	const char *lbl_lang;
	const char *lbl_start;
	const char *val_split_fmt;
	const char *mode_coop;
	const char *mode_dm;
	const char *mode_ctf;
	const char *bots_off;
	const char *bots_fmt;
	const char *wpn_all;
	const char *wpn_classic;
	const char *press_start;
	const char *player_pad_fmt;
	const char *pad_ready;
	const char *pad_plug;
	const char *pad_inactive;
	// Loading & HUD
	const char *loading_fmt;
	const char *portal_open;
	const char *reloading;
	const char *score_lbl;
	const char *hud_ctf_fmt;
	const char *hud_dm_fmt;
	const char *hud_coop_fmt;
	// Pause / Game Over / Results
	const char *pause_resume;
	const char *pause_restart;
	const char *pause_menu;
	const char *gameover_score_fmt;
	const char *win_blue;
	const char *win_red;
	const char *win_draw;
	const char *match_complete;
	const char *results_ctf_fmt;
	const char *results_player_fmt;
	const char *results_hint;
} Pg3dStrings;

static inline const Pg3dStrings *pg3d_loc_get(Pg3dLang lang)
{
	static const Pg3dStrings k_en = {
		.lang_name = "ENGLISH",
		.menu_play = "PLAY CAMPAIGN",
		.menu_local = "LOCAL 1P-4P / MAPS",
		.audio_on = "AUDIO: ON",
		.audio_off = "AUDIO: OFF",
		.menu_lang_fmt = "LANGUAGE: %s",
		.menu_quit = "QUIT",
		.menu_footer_fmt = "PG3D-2.7/2.8 XBOX 360  |  %d MAPS  %u WEAPONS  |  %u FPS",
		.lobby_title = "LOCAL MULTIPLAYER & MAPS",
		.lbl_players = "LOCAL PLAYERS",
		.lbl_map = "ORIGINAL MAP",
		.lbl_mode = "GAME MODE",
		.lbl_bots = "AI BOTS (DM/CTF)",
		.lbl_weapons = "WEAPON UNLOCK",
		.lbl_sens = "LOOK SENS",
		.lbl_lang = "LANGUAGE",
		.lbl_start = "START MATCH",
		.val_split_fmt = "<  %dP SPLIT-SCREEN  >",
		.mode_coop = "CO-OP CAMPAIGN",
		.mode_dm = "DEATHMATCH",
		.mode_ctf = "CAPTURE THE FLAG",
		.bots_off = "OFF",
		.bots_fmt = "%d BOTS",
		.wpn_all = "ALL 14 WEAPONS",
		.wpn_classic = "CLASSIC PROGRESSION",
		.press_start = "[ PRESS A / START ]",
		.player_pad_fmt = "PLAYER %d (PAD %d)",
		.pad_ready = "CONNECTED - READY",
		.pad_plug = "ASSIGNED - PLUG IN PAD",
		.pad_inactive = "INACTIVE",
		.loading_fmt = "LOADING %s... (%dP %s)",
		.portal_open = "PORTAL OPEN!",
		.reloading = "RELOADING",
		.score_lbl = "SCORE",
		.hud_ctf_fmt = "B:%d R:%d %d:%02d",
		.hud_dm_fmt = "K:%d %d:%02d",
		.hud_coop_fmt = "L:%d S:%d",
		.pause_resume = "RESUME",
		.pause_restart = "RESTART LEVEL",
		.pause_menu = "MAIN MENU",
		.gameover_score_fmt = "SCORE: %d",
		.win_blue = "BLUE TEAM WINS!",
		.win_red = "RED TEAM WINS!",
		.win_draw = "MATCH DRAW!",
		.match_complete = "MATCH COMPLETE!",
		.results_ctf_fmt = "BLUE %d  -  %d RED",
		.results_player_fmt = "P%d   KILLS: %d   DEATHS: %d",
		.results_hint = "A / START: REMATCH   B: MENU",
	};

	static const Pg3dStrings k_ptbr = {
		.lang_name = "PORTUGUÊS (BR)",
		.menu_play = "JOGAR CAMPANHA",
		.menu_local = "LOCAL 1P-4P / MAPAS",
		.audio_on = "ÁUDIO: LIGADO",
		.audio_off = "ÁUDIO: DESLIGADO",
		.menu_lang_fmt = "IDIOMA: %s",
		.menu_quit = "SAIR",
		.menu_footer_fmt = "PG3D-2.7/2.8 XBOX 360  |  %d MAPAS  %u ARMAS  |  %u FPS",
		.lobby_title = "MULTIJOGADOR LOCAL E MAPAS",
		.lbl_players = "JOGADORES LOCAIS",
		.lbl_map = "MAPA ORIGINAL",
		.lbl_mode = "MODO DE JOGO",
		.lbl_bots = "BOTS IA (DM/CTF)",
		.lbl_weapons = "LIBERAR ARMAS",
		.lbl_sens = "SENSIBILIDADE",
		.lbl_lang = "IDIOMA",
		.lbl_start = "INICIAR PARTIDA",
		.val_split_fmt = "<  %dP TELA DIVIDIDA  >",
		.mode_coop = "CAMPANHA CO-OP",
		.mode_dm = "MATA-MATA",
		.mode_ctf = "CAPTURAR BANDEIRA",
		.bots_off = "DESLIGADO",
		.bots_fmt = "%d BOTS",
		.wpn_all = "TODAS AS 14 ARMAS",
		.wpn_classic = "PROGRESSÃO CLÁSSICA",
		.press_start = "[ APERTE A / START ]",
		.player_pad_fmt = "JOGADOR %d (CTL %d)",
		.pad_ready = "CONECTADO - PRONTO",
		.pad_plug = "ATRIBUÍDO - CONECTE CTL",
		.pad_inactive = "INATIVO",
		.loading_fmt = "CARREGANDO %s... (%dP %s)",
		.portal_open = "PORTAL ABERTO!",
		.reloading = "RECARREGANDO",
		.score_lbl = "PONTOS",
		.hud_ctf_fmt = "A:%d V:%d %d:%02d",
		.hud_dm_fmt = "K:%d %d:%02d",
		.hud_coop_fmt = "F:%d P:%d",
		.pause_resume = "CONTINUAR",
		.pause_restart = "REINICIAR FASE",
		.pause_menu = "MENU PRINCIPAL",
		.gameover_score_fmt = "PONTOS: %d",
		.win_blue = "EQUIPE AZUL VENCEU!",
		.win_red = "EQUIPE VERMELHA VENCEU!",
		.win_draw = "EMPATE!",
		.match_complete = "PARTIDA FINALIZADA!",
		.results_ctf_fmt = "AZUL %d  -  %d VERM",
		.results_player_fmt = "J%d   ABATES: %d   MORTES: %d",
		.results_hint = "A / START: REVANCHE   B: MENU",
	};

	static const Pg3dStrings k_ru = {
		.lang_name = "РУССКИЙ (БЕТА)",
		.menu_play = "КАМПАНИЯ",
		.menu_local = "ИГРА 1-4 / КАРТЫ",
		.audio_on = "ЗВУК: ВКЛ",
		.audio_off = "ЗВУК: ВЫКЛ",
		.menu_lang_fmt = "ЯЗЫК: %s",
		.menu_quit = "ВЫХОД",
		.menu_footer_fmt = "PG3D-2.7/2.8 XBOX 360  |  %d КАРТ  %u ОРУЖ.  |  %u FPS",
		.lobby_title = "ЛОКАЛЬНАЯ ИГРА И КАРТЫ",
		.lbl_players = "ИГРОКИ",
		.lbl_map = "КАРТА",
		.lbl_mode = "РЕЖИМ ИГРЫ",
		.lbl_bots = "БОТЫ (DM/CTF)",
		.lbl_weapons = "ОРУЖИЕ",
		.lbl_sens = "ЧУВСТВ.",
		.lbl_lang = "ЯЗЫК",
		.lbl_start = "НАЧАТЬ МАТЧ",
		.val_split_fmt = "<  %d ИГР. ЭКРАН  >",
		.mode_coop = "КООП КАМПАНИЯ",
		.mode_dm = "БОЙ НАСМЕРТЬ",
		.mode_ctf = "ЗАХВАТ ФЛАГА",
		.bots_off = "ВЫКЛ",
		.bots_fmt = "БОТОВ: %d",
		.wpn_all = "ВСЕ 14 ОРУЖИЙ",
		.wpn_classic = "КЛАССИКА",
		.press_start = "[ НАЖМИТЕ A / START ]",
		.player_pad_fmt = "ИГРОК %d (ГЕЙМП. %d)",
		.pad_ready = "ПОДКЛЮЧЁН - ГОТОВ",
		.pad_plug = "ПОДКЛЮЧИТЕ ГЕЙМПАД",
		.pad_inactive = "НЕАКТИВЕН",
		.loading_fmt = "ЗАГРУЗКА %s... (%dП %s)",
		.portal_open = "ПОРТАЛ ОТКРЫТ!",
		.reloading = "ПЕРЕЗАРЯДКА",
		.score_lbl = "СЧЁТ",
		.hud_ctf_fmt = "С:%d К:%d %d:%02d",
		.hud_dm_fmt = "У:%d %d:%02d",
		.hud_coop_fmt = "О:%d С:%d",
		.pause_resume = "ПРОДОЛЖИТЬ",
		.pause_restart = "ЗАНОВО",
		.pause_menu = "ГЛАВНОЕ МЕНЮ",
		.gameover_score_fmt = "СЧЁТ: %d",
		.win_blue = "ПОБЕДА СИНИХ!",
		.win_red = "ПОБЕДА КРАСНЫХ!",
		.win_draw = "НИЧЬЯ!",
		.match_complete = "МАТЧ ОКОНЧЕН!",
		.results_ctf_fmt = "СИНИЕ %d  -  %d КРАСН",
		.results_player_fmt = "И%d   УБИЙСТВ: %d   СМЕРТЕЙ: %d",
		.results_hint = "A / START: РЕВАНШ   B: МЕНЮ",
	};

	if (lang == PG3D_LANG_PT_BR) return &k_ptbr;
	if (lang == PG3D_LANG_RU) return &k_ru;
	return &k_en;
}

static inline const char *pg3d_loc_map_name(Pg3dLang lang, const char *en)
{
	if (!en || lang == PG3D_LANG_EN) return en ? en : "";
	typedef struct { const char *en, *pt, *ru; } Pair;
	static const Pair k_maps[] = {
		{ "CEMETERY",  "CEMITÉRIO",    "КЛАДБИЩЕ" },
		{ "MAZE",      "LABIRINTO",    "ЛАБИРИНТ" },
		{ "CITY",      "CIDADE",       "ГОРОД" },
		{ "HOSPITAL",  "HOSPITAL",     "БОЛЬНИЦА" },
		{ "GLUK",      "GLUK",         "ГЛЮК" },
		{ "ARENA",     "ARENA",        "АРЕНА" },
		{ "AREA 51",   "ÁREA 51",      "ЗОНА 51" },
		{ "ARENA OLD", "ARENA ANTIGA", "СТАРАЯ АРЕНА" },
		{ "PRISON",    "PRISÃO",       "ТЮРЬМА" },
		{ "ARENA 2.8", "ARENA 2.8",    "АРЕНА 2.8" },
		{ "GLUK DAY",  "GLUK DIA",     "ГЛЮК ДЕНЬ" },
		{ "FOREST",    "FLORESTA",     "ЛЕС" },
		{ "FARM",      "FAZENDA",      "ФЕРМА" },
	};
	for (unsigned i = 0; i < sizeof(k_maps) / sizeof(k_maps[0]); i++) {
		if (strcmp(en, k_maps[i].en) == 0)
			return lang == PG3D_LANG_PT_BR ? k_maps[i].pt : k_maps[i].ru;
	}
	return en;
}

static inline const char *pg3d_loc_weapon_name(Pg3dLang lang, const char *en)
{
	if (!en || lang == PG3D_LANG_EN) return en ? en : "";
	typedef struct { const char *en, *pt, *ru; } Pair;
	static const Pair k_wpns[] = {
		{ "PIXEL GUN",    "ARMA PIXEL",      "ПИКСЕЛЬ ГАН" },
		{ "SHOTGUN",      "ESCOPETA",        "ДРОБОВИК" },
		{ "UZI",          "UZI",             "УЗИ" },
		{ "COLT .45",     "COLT .45",        "КОЛЬТ .45" },
		{ "M249",         "M249",            "М249" },
		{ "PICKAXE",      "PICARETA",        "КИРКА" },
		{ "COMBAT KNIFE", "FACA DE COMBATE", "БОЕВОЙ НОЖ" },
		{ "MINIGUN",      "METRALHADORA",    "МИНИГАН" },
		{ "RAILGUN",      "CANHÃO RAIL",     "РЕЛЬСОТРОН" },
		{ "M16 RIFLE",    "RIFLE M16",       "ВИНТОВКА М16" },
	};
	for (unsigned i = 0; i < sizeof(k_wpns) / sizeof(k_wpns[0]); i++) {
		if (strcmp(en, k_wpns[i].en) == 0)
			return lang == PG3D_LANG_PT_BR ? k_wpns[i].pt : k_wpns[i].ru;
	}
	return en;
}

static inline const char *pg3d_loc_banner(Pg3dLang lang, const char *en)
{
	if (!en || lang == PG3D_LANG_EN) return en ? en : "";
	typedef struct { const char *en, *pt, *ru; } Pair;
	static const Pair k_b[] = {
		{ "BLUE FLAG DROPPED!",  "BANDEIRA AZUL CAIU!",         "СИНИЙ ФЛАГ УРОНЕН!" },
		{ "RED FLAG DROPPED!",   "BANDEIRA VERMELHA CAIU!",     "КРАСНЫЙ ФЛАГ УРОНЕН!" },
		{ "BLUE STOLE RED FLAG!","AZUL ROUBOU A BANDEIRA!",     "СИНИЕ УКРАЛИ ФЛАГ!" },
		{ "RED STOLE BLUE FLAG!","VERMELHO ROUBOU A BANDEIRA!", "КРАСНЫЕ УКРАЛИ ФЛАГ!" },
		{ "BLUE FLAG RETURNED!", "BANDEIRA AZUL DEVOLVIDA!",    "СИНИЙ ФЛАГ ВОЗВРАЩЁН!" },
		{ "RED FLAG RETURNED!",  "BANDEIRA VERMELHA DEVOLVIDA!","КРАСНЫЙ ФЛАГ ВОЗВРАЩЁН!" },
		{ "BLUE TEAM SCORES!",   "PONTO DA EQUIPE AZUL!",       "ОЧКО СИНИМ!" },
		{ "RED TEAM SCORES!",    "PONTO DA EQUIPE VERMELHA!",   "ОЧКО КРАСНЫМ!" },
	};
	for (unsigned i = 0; i < sizeof(k_b) / sizeof(k_b[0]); i++) {
		if (strcmp(en, k_b[i].en) == 0)
			return lang == PG3D_LANG_PT_BR ? k_b[i].pt : k_b[i].ru;
	}
	return en;
}

#endif
