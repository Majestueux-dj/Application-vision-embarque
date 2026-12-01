cmake_minimum_required(VERSION 3.16)
project(vision-app VERSION 0.1 LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

# Release par défaut (optimisations -O3)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

add_compile_options(-Wall -Wextra)

# sur la carte il n'y a pas d'écran -> la recette Yocto met -DAVEC_AFFICHAGE=OFF
option(AVEC_AFFICHAGE "Affichage avec opencv highgui (option -D)" ON)
option(AVEC_TESTS "Compiler les tests" ON)

find_package(Threads REQUIRED)

set(MODULES_OPENCV core imgproc imgcodecs)
if(AVEC_AFFICHAGE)
  list(APPEND MODULES_OPENCV highgui)
endif()
find_package(OpenCV REQUIRED COMPONENTS ${MODULES_OPENCV})
message(STATUS "OpenCV trouvé : ${OpenCV_VERSION}")

# tout sauf main.c dans une petite librairie, comme ça les tests peuvent l'utiliser
add_library(vision STATIC
  src/camera.c
  src/partage.c
  src/traitement.cpp
)
target_include_directories(vision PUBLIC src ${OpenCV_INCLUDE_DIRS})
target_link_libraries(vision PUBLIC Threads::Threads ${OpenCV_LIBS})
if(AVEC_AFFICHAGE)
  target_compile_definitions(vision PRIVATE AVEC_AFFICHAGE)
endif()

add_executable(vision-app src/main.c)
target_link_libraries(vision-app PRIVATE vision)

install(TARGETS vision-app DESTINATION bin)

if(AVEC_TESTS)
  enable_testing()

  add_executable(test_partage tests/test_partage.c)
  target_link_libraries(test_partage PRIVATE vision)
  add_test(NAME partage COMMAND test_partage)

  add_executable(test_traitement tests/test_traitement.c)
  target_link_libraries(test_traitement PRIVATE vision)
  add_test(NAME traitement COMMAND test_traitement)

  # test de tout le programme avec la mire (pas besoin de caméra)
  add_test(NAME programme_complet COMMAND vision-app -t -f 200 -n 300 -p 1)
endif()
