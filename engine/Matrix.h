#pragma once
#include <vector>
#include <cassert>
#include <type_traits>
template <typename T>

class Matrix {
public:
    Matrix() = delete;
    Matrix(const int& rowCount, const int& columnCount, const int& tileSizex, const int& tileSizey, const T& defaultValue = T{}) : rowCount(rowCount), columnCount(columnCount), rowSize(columnCount), columnSize(rowCount),
        tileSizex(tileSizex) ,tileSizey(tileSizey),mStorage(rowCount * columnCount, defaultValue) {
        assert(rowCount > 0 && columnCount > 0);
    }

    decltype(auto) operator()(int i, int j) const {
        assert((i >= 0 && i < rowCount && j >=0 && j < columnCount) && "Index out of bounds");
        return mStorage[i * rowSize + j];
    }


    decltype(auto) operator()(int i, int j)  {
        assert((i >= 0 && i < rowCount && j >=0 && j < columnCount) && "Index out of bounds");
        return mStorage[i * rowSize + j];
    }

    [[nodiscard]] int GetRowCount() const {return rowCount;}
    [[nodiscard]] int GetColumnCount() const {return columnCount;}

    const int rowCount;
    const int columnCount;

    const int rowSize;
    const int columnSize;

    const int tileSizex;
    const int tileSizey;
private:
    std::vector<T> mStorage;
};