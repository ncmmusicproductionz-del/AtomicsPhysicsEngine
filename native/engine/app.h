// The planet: what the start menu sees of it. See app.cpp.
#pragma once
#include "../platform/platform.h"
#include <string>
#include <cstdint>
#include <cstdio>
#include <array>
#include <vector>

namespace app {
// it has been started in this run
bool loaded();
// headless world-creation radius in km; a future start-menu slider sets this before the first sandbox world is made
double worldRadiusKm();
void setWorldRadiusKm(double km);
double planetScale();
void setPlanetScale(double scale);
// is it the survival game that is open?
bool wild();
// set the survival world seed before entering; 0 is the default world
void setSeed(uint32_t seed);
uint32_t seed();
// windowed, borderless or full screen, as the Esc menu has it (Settings::WINDOW)
int window();
// show it (and start it the first time). changed: the start menu has written new settings; survival: which game
bool enter(platform::NativeWindow engineWindow, const platform::Path& docsDir, bool test, bool changed, bool survival,
           std::string& err);
// hide it, stop its clock and its sound
void leave();
// the engine's window is being closed: stop loading
void closing();
// the last thing the program does: the driver may still be at work in the background, and a normal end would wait for it
void end();
// the engine's window changed size
void resize();
// one frame; false: the player asked for the menu
bool frame();
// waterfalls: where the nearest are, and the nearest one seen from all round
std::string testFalls(void (*pump)());
std::string testThings(void (*pump)());  // crate, can, shovel, bucket, cup and stick close up
std::string testPlants(void (*pump)());  // the small plants close up
std::string testDive(void (*pump)());  // into a thing, down to the Planck length
std::string testLook(void (*pump)());  // props close up, clouds, mist, moon, mirrors
// the mountains: seen from the beach, from their slopes and tops, and dug into
std::string testPeaks(void (*pump)());
// blasts, towers, rain, the giant wave, pulling the ground, drawing out a ball of water
std::string testForce(void (*pump)());
std::string testSpeed(void (*pump)());
// the worn land and the rock formations, before and after, and the ground on both sides alike     // frame rate with real frame
// times, and what each pass costs
std::string testSurvival(void (*pump)());  // the survival game: its planet, tools, caves, buildings
std::string testTerrain(void (*pump)());
// every page of the Esc menu, every quality level with its frame rate, clouds from inside and above
std::string testMenu(void (*pump)());
std::string testTickets();  // F1 ticket storage, draft typing and PNG thumbnails
std::string testScenery(void (*pump)());  // palms, dunes, fields, woods and coves, seen from the ground
// wind, rain, storm, the way to the moon, its ground and its gravity
std::string testWeather(void (*pump)(), const wchar_t* only);
// every power, the water brush, breaking and cutting rock, the sandbox in space, blowing up the moon
std::string testPowers(void (*pump)(), const wchar_t* only);
std::string testRocks(void (*pump)());  // boulders, and sand dropped on them
// each way of making the picture, its frame rate and how close it comes to full size
std::string testPicture(void (*pump)());
// the planet: views from the ground to space, then every tool and material there with the real controls; returns a report
std::string testPlanet(void (*pump)(), bool pictures);
// pick up, shape, throw, fill a bucket, pour, again and again; returns a report
std::string testLoop(void (*pump)(), int rounds);
std::string filmTour(void (*pump)());  // a round of the whole game, filmed with the recorder at its best
// records the trailer shots; only: their numbers, each with a space on both sides
std::string filmTrailer(void (*pump)(), const wchar_t* only);
}  // namespace app
