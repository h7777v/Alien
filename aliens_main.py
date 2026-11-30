#------------- IMPORTS -----------------
import loader
import ctypes

import game_framework.sprite_tools
from game_framework.sprite_tools import load_directional_sprite_sheet, load_sprite_sheet_row, DirectionalAnimation
from game_framework import SpriteObject

try:
    import pygame
except ModuleNotFoundError:
    from game_framework.pygame_stub import pygame

from game_framework.app import GameApp
from game_framework.game_object import GameObject, ScreenSize
from game_framework.rectangle import Rectangle
from game_framework import sprite_tools
from game_framework.sprite_tools import Animation

#------

PLAYER_SPEED = 15
UFO_SPEED = 8
BULLET_SPEED = -20

BACKGROUND_IMAGE = "images/space_background.jpg"
PLAYER_SPRITE_PATH = "images/sprites/fighter_sprite_frames.png"
UFO_SPRITE_PATH = "images/sprites/ufo_sprite_1_frames.png"
LASER_SOUND_FILE = "sounds/laser_sound.mp3"

# -----

SCREEN_WIDTH = 1000
SCREEN_HEIGHT = 600

craterDifficulty = 2600000000000000
seed = 12345
bias = 0.7

SOUNDS = ((1, "ground"), (2, "ufo_dead"), (4, "ufo_hit"), (8, "wave_past"))

# keys

W = False
A = False
S = False
D = False
SPACE = False

# Adjust these to match the actual sprite sheet image sizes.
PLAYER_FRAME_WIDTH = 72
PLAYER_FRAME_HEIGHT = 72
PLAYER_FRAME_COUNT = 3
PLAYER_DIRECTIONS = ["right", "idle", "left"]


def bullet_update_handler(obj:GameObject, scree_size:ScreenSize) -> None:
    if not obj.active:
        return

    obj.y = obj.y + obj.vy
    if obj.y <= 0:
        obj.active = False

def draw_bullet_handler(obj: GameObject, surface):
    if not obj.active:
        return

    rect = obj.get_rect()
    pygame.draw.rect(surface, obj.color, rect)

def ufo_update_handler(ufo:SpriteObject, scree_size:ScreenSize) -> None:
    ufo.y = ufo.y + ufo.vy

    if ufo.y + ufo.height > scree_size[1]:
        ufo.x = random.randint(0,scree_size[0] - ufo.width)
        ufo.y = 0
    ufo.update_animation()
    app = ufo.app

    bullet = app.get_object('bullet')
    if is_colliding(ufo, bullet):
        ufo.x =  random.randint(0,scree_size[0] - ufo.width)
        ufo.y = 0
        bullet.active = False


def player_update_handler(player: SpriteObject, screen_size: ScreenSize) -> None:
    player.x = player.x + player.vx

    # Keep the player inside the screen.
    player.x = max(0, min(player.x, screen_size[0] - player.width))

    # Animate only while moving.
    if player.vx > 0:
        player.set_animation("right", True)
        player.update_animation()
    elif player.vx < 0:
        player.set_animation("left", True)
        player.update_animation()
    else:
        player.set_animation("idle", True)


# important stuff

def handle_keydown(app: GameApp, event) -> None:
    global W, A, S, D, SPACE
    if event.key == pygame.K_w or event.key == pygame.K_UP:
        W = True
    elif event.key == pygame.K_a or event.key == pygame.K_LEFT:
        A = True
    elif event.key == pygame.K_s or event.key == pygame.K_DOWN:
        S = True
    elif event.key == pygame.K_d or event.key == pygame.K_RIGHT:
        D = True
    elif event.key == pygame.K_SPACE:
        SPACE = True

def handle_keyup(app: GameApp, event) -> None:
    global W, A, S, D, SPACE
    if event.key == pygame.K_w or event.key == pygame.K_UP:
        W = False
    elif event.key == pygame.K_a or event.key == pygame.K_LEFT:
        A = False
    elif event.key == pygame.K_s or event.key == pygame.K_DOWN:
        S = False
    elif event.key == pygame.K_d or event.key == pygame.K_RIGHT:
        D = False
    elif event.key == pygame.K_SPACE:
        SPACE = False

def update_screen(obj: GameObject, _) -> None:
    print(obj.app.clock.get_fps())
    global W, A, S, D, SPACE
    loader.renderer.controls(W, A, S, D, SPACE)
    over = obj.app.get_object("GameOver")
    stuff = loader.renderer.get_stuff()
    if loader.renderer.get_stuff() % 2 == 1:
        over.active = True
    for bit, name in SOUNDS:
        if stuff & bit and not obj.prev & bit:  # pyright: ignore[reportAttributeAccessIssue]
            obj.app.play_sound(name)  # pyright: ignore[reportOptionalMemberAccess]
    obj.prev = loader.renderer.get_stuff()  # pyright: ignore[reportAttributeAccessIssue]

def crosshair_draw_handler(obj: GameObject, surface) -> None:
    pygame.draw.line(
        surface, (0, 255, 0),
        (surface.get_width() // 2 - 10, surface.get_height() // 2),
        (surface.get_width() // 2 + 10, surface.get_height() // 2),
        2,
    )
    pygame.draw.line(
        surface, (0, 255, 0),
        (surface.get_width() // 2, surface.get_height() // 2 - 10),
        (surface.get_width() // 2, surface.get_height() // 2 + 10),
        2,
    )

class GameOver(GameObject):
    def __init__(self) -> None:
        super().__init__(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT)
        self.active = False
        self.dim = pygame.Surface((SCREEN_WIDTH, SCREEN_HEIGHT), pygame.SRCALPHA)
        self.dim.fill((0, 0, 0, 160))
        self.title = pygame.font.Font(None, 96).render("GAME OVER", True, (255, 60, 60))
        self.title_pos = self.title.get_rect(center=(SCREEN_WIDTH // 2, SCREEN_HEIGHT // 2 - 30))
        self.sub = pygame.font.Font(None, 48).render("YOU DIED", True, (255, 255, 255))
        self.sub_pos = self.sub.get_rect(center=(SCREEN_WIDTH // 2, SCREEN_HEIGHT // 2 + 40))
        self.set_draw_handler(game_over_draw_handler)

def game_over_draw_handler(obj: GameOver, surface: pygame.Surface) -> None:
    if obj.active:
        surface.blit(obj.dim, (0, 0))
        surface.blit(obj.title, obj.title_pos)
        surface.blit(obj.sub, obj.sub_pos)

class Stuff(GameObject):
    def __init__(self) -> None:
        super().__init__(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT)
        self.font = pygame.font.Font(None, 36)
        self.set_draw_handler(stuff_draw_handler)

    def draw_text(self, surface: pygame.Surface, text: str, **anchor: tuple[int, int]) -> None:
        img = self.font.render(text, True, (255, 255, 255))
        surface.blit(img, img.get_rect(**anchor))

def stuff_draw_handler(obj: Stuff, surface: pygame.Surface) -> None:
    obj.draw_text(surface, f"HP {loader.renderer.get_health():.2f}", bottomleft=(20, SCREEN_HEIGHT - 20))
    obj.draw_text(surface, f"SPEED {loader.renderer.get_speed():.1f}m/s", bottomright=(SCREEN_WIDTH - 20, SCREEN_HEIGHT - 20))

def screen_draw_handler(obj: GameObject, surface) -> None:
    surface.blit(
        pygame.image.frombuffer(
            memoryview(
                ctypes.cast(
                    loader.renderer.draw_frame(),
                    ctypes.POINTER(ctypes.c_uint32 * (SCREEN_WIDTH * SCREEN_HEIGHT)),
                ).contents
            ).cast("B"),
            (SCREEN_WIDTH, SCREEN_HEIGHT),
            "BGRA",
        ),
        (obj.x, obj.y),
    )

def build_app() -> GameApp:
    app = GameApp(width=1000, height=600, title="UFO Shooter", bg_color=(255, 255, 255))
    screen = GameObject(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT)
    crosshair = GameObject(0, 0, 0, 0)

    pygame.font.init()

    loader.renderer.terrain_init(seed, craterDifficulty, bias)

    if not loader.renderer.framebuffer_init(SCREEN_WIDTH, SCREEN_HEIGHT):
        raise RuntimeError("Failed to initialise framebuffer (OOM)")
    if not loader.renderer.Zbuffer_init(SCREEN_WIDTH, SCREEN_HEIGHT):
        loader.renderer.framebuffer_destroy()
        raise RuntimeError("Failed to initialise Z-buffer (OOM)")

    screen.set_draw_handler(screen_draw_handler)
    screen.set_update_handler(update_screen)

    crosshair.set_draw_handler(crosshair_draw_handler)

    loader.renderer.cpu_init()
    loader.renderer.init_camera(ctypes.c_float(500.0))
    loader.renderer.init_stars()

    loader.renderer.update_camera(0, 50, 0, 0, -0.3, 0)

    app.add_sound("ground", "assets/sounds/Explosion effect.mp3", 1)
    app.add_sound("ufo_dead", "assets/sounds/Explosion effect.mp3", 1)
    app.add_sound("ufo_hit", "assets/sounds/mixkit-metallic-sword-strike-2160.wav", 1)
    app.add_sound("wave_past", "assets/sounds/Next stage sound.mp3", 1)

    screen.prev = 0  # pyright: ignore[reportAttributeAccessIssue]

    app.add_object("Screen", screen)
    app.add_object("Crosshair", crosshair)

    app.add_object("GameOver", GameOver())
    app.add_object("Stuff", Stuff())

    app.set_keydown_handler(handle_keydown)
    app.set_keyup_handler(handle_keyup)

    return app

if __name__ == "__main__":
    build_app().on_execute()
