# PocketJS の C SDK が使えるかの確認: kzpocket を組み込み、実行ファイルにリンクして動かす
cmake_minimum_required(VERSION 3.19)
project(sdk_smoke C CXX)
add_subdirectory(../.. kzpocket)
add_executable(sdk_smoke main.cpp)
target_link_libraries(sdk_smoke PRIVATE kzpocket)
