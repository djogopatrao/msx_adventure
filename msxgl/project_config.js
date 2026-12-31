// MSX Adventure - configuracao do MSXgl (use o build.sh)
//   target=ROM_32K   cartucho (dist/adventure.rom)
//   target=DOS2      programa para o MSX-DOS 2 (dist/ADVENT.COM)
const isDOS = process.argv.some(arg => /^target=dos/i.test(arg));

ProjName = "adventure";
ProjModules = [ "adventure", "object", "room", "video", "sound", "system_msx", "gen/data" ];
LibModules = [ "system", "bios", "vdp", "input", "memory", "math" ];

Machine = "1";			// so o que existe no MSX1; o video.c acrescenta a tela 4 no MSX2
Target = "ROM_32K";
AppSignature = true;
AppCompany = "RG";		// Rutabagagames
AppID = "AD";

if (isDOS)
{
	LibModules = LibModules.filter(m => m !== "bios" && m !== "math" && m !== "vdp");	// so ocupariam espaco; ver tools/trim_net.py
	// 0100h codigo; AA70h interrupcao, player, musicas e acesso aos dados; B800h variaveis.
	// O build.sh confere estes limites no mapa e junta os dados compactados ao arquivo.
	// ADV_LINK=stub: sem rede, para os testes das regras.
	const isStub = (process.env.ADV_LINK === "stub");
	OutDir = isStub ? "./out/stub/" : "./out/dos/";
	ProjModules.push("gen/math", "gen/vdp", "assets", "netgame", "world", "bots", "panel", "menu");
	if (isStub)
		ProjModules.push("link_stub");
	else
	{
		ProjModules.push("link_party", "gen/net", "gen/net_unapi", "gen/net_party");		// tools/trim_net.py
	}
	AddSources = [ "gen/music_dos.asm" ];
	CompileOpt = "-DADV_DOS=1";
	LinkOpt = "-Wl-b_HIMEM=0xAA70";
	ForceRamAddr = 0xB800;
}
else
{
	AddSources = [ "gen/music.asm" ];
	LibModules.push("arkos/akm_player", "compress/pletter");
	if (process.env.ADV_LEVEL)		// fase do editor (tools/editor/build_level.py)
		CompileOpt = "-DADV_LEVEL=1";
}

Optim = isDOS ? "Size" : "Speed";	// o .COM leva tambem a partida em rede
CompileComplexity = isDOS ? "40000" : "Default";	// o .COM so cabe com a busca mais demorada
Verbose = false;
CompileJobs = 6;			// arquivos compilados ao mesmo tempo
